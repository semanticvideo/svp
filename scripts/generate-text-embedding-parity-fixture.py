#!/usr/bin/env python3
# /// script
# requires-python = "==3.12.*"
# dependencies = [
#   "blake3==1.0.12",
#   "einops==0.8.2",
#   "huggingface-hub==0.36.2",
#   "numpy==2.5.5",
#   "onnxruntime==1.32.0",
#   "safetensors==0.8.0",
#   "tokenizers==0.22.2",
#   "torch==2.15.0",
#   "transformers==4.57.6",
# ]
# ///
"""Generate the text-embedding reference parity fixture.

This is one-time reference tooling, not an SVP runtime dependency. It reads
the pinned nomic-embed-text-v1.5 bundle from the installed model cache,
verifies it against the reference model set, tokenizes a fixed input set with
the upstream tokenizer at the pinned revision, runs the pinned ONNX graph, and
writes exact token IDs, attention masks and float32 vectors. The upstream
PyTorch model at the same revision is run on every sequence to prove the
pinned graph reproduces the reference output before anything is written.

Downloads go to the caller's work directory, never into the repository.
"""

import argparse
import importlib.metadata
import json
import platform
import sys
from pathlib import Path

import blake3
import numpy as np
import onnxruntime
import torch
import torch.nn.functional as F
from huggingface_hub import snapshot_download
from tokenizers import Tokenizer
from transformers import AutoModel


SCHEMA_VERSION = "svp-text-embedding-parity-fixture-1"
MODEL_ID = "model_nomic_embed_text_v1_5"
REGISTRY_PATH = Path("spec/registries/reference-model-set.json")
OUTPUT_DIR = Path("packages/svp-vision/tests/fixtures/text_embedding_parity")

# Upstream modeling code for the NomicBertModel architecture named by the
# pinned config's auto_map. Pinned so the reference forward pass is fixed.
REFERENCE_CODE_REPO = "nomic-ai/nomic-bert-2048"
REFERENCE_CODE_REVISION = "7710840340a098cfb869c4f65e87cf2b1b70caca"
UPSTREAM_FILES = [
    "config.json",
    "tokenizer.json",
    "tokenizer_config.json",
    "special_tokens_map.json",
    "sentence_bert_config.json",
    "vocab.txt",
    "model.safetensors",
]

# Task instruction prefixes from the upstream model card.
DOCUMENT_PREFIX = "search_document: "
QUERY_PREFIX = "search_query: "

# Reference postprocessing from the upstream model card: attention-mask mean
# pooling, layer_norm over the full dimension without affine parameters, then
# L2 normalization. The epsilons are the upstream helper and torch defaults.
MEAN_POOL_MASK_FLOOR = 1e-9
LAYER_NORM_EPS = 1e-5
L2_EPS = 1e-12

# The `current_svp` recipe is SVP's text path before the
# nomic_text_v1_5_search_v1 contract, kept as a historical baseline that no
# SVP code produces any more: content truncated to 512 tokens including
# [CLS] and [SEP], no prefix, mean pooling, then L2.
SVP_CURRENT_MAX_TOKENS = 512
SPECIAL_TOKENS_PER_SEQUENCE = 2

# Sentence repeated to build the two length cases. Mixed scripts so the long
# inputs also exercise multilingual tokenization.
LENGTH_SENTENCE = (
    "The archive holds field notes, 地图 and Ελληνικά captions from 1998; "
    "каждая запись — один кадр. "
)

FIXED_INPUTS = [
    ("plain_english", "The quick brown fox jumps over the lazy dog."),
    ("punctuation_attached",
     "Hello, world! (Re-)start at 9:30am—don't stop... \"quoted\"; e.g. U.S.A./EU"),
    ("numbers_and_currency",
     "Revenue grew 12.5% to $3,400,000 in Q3 2024 (vs. 2,950,000)."),
    ("mixed_case_acronyms", "NASA's JWST observed GN-z11 with NIRSpec."),
    ("url_and_email", "See https://example.com/path?q=1&x=y or mail info@example.org"),
    ("chinese", "今天天气很好，我们去公园散步吧。"),
    ("japanese", "東京タワーは日本の有名な観光地です。ひらがなとカタカナ"),
    ("korean", "서울은 대한민국의 수도입니다."),
    ("arabic", "مرحبا بالعالم، هذه جملة تجريبية."),
    ("cyrillic", "Привет, мир! Это тестовое предложение."),
    ("devanagari", "नमस्ते दुनिया, यह एक परीक्षण वाक्य है।"),
    ("greek", "Η γρήγορη καφέ αλεπού πηδά."),
    ("accented_latin",
     "Café crème brûlée à la française: naïve Zoë in São Paulo, Ångström, Øresund, Straße."),
    ("mixed_scripts", "Price 价格 цена سعر कीमत prix τιμή 가격"),
    ("emoji", "Great job 👍🏽🎉 see you at 🏠! ❤️"),
    ("emoji_zwj_and_flag", "👨‍👩‍👧‍👦 family 🇺🇸 flag"),
    ("fullwidth_forms", "ＦＵＬＬＷＩＤＴＨ ＡＢＣ １２３"),
    ("unicode_spaces", "non breaking em　ideographic​zero width"),
    ("control_characters", "line one\tcolumn\nline two\r\nend\u0000\u0007bell"),
    ("ascii_word_over_100_chars", "prefix " + "abcdefghij" * 12 + " suffix"),
    ("cyrillic_word_over_100_bytes_under_100_chars",
     "слово " + "достопримечательность" * 3 + " конец"),
    ("long_german_compound",
     "Donaudampfschifffahrtselektrizitätenhauptbetriebswerkbauunterbeamtengesellschaft"),
    ("long_finnish_and_turkish_words",
     "lentokonesuihkuturbiinimoottoriapumekaanikkoaliupseerioppilas "
     "Muvaffakiyetsizleştiricileştiriveremeyebileceklerimizdenmişsinizcesine"),
    ("single_character", "a"),
    ("single_punctuation", "."),
    ("whitespace_only", " \t\n  　 "),
    ("empty", ""),
]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(message)


def blake3_file(path: Path) -> str:
    hasher = blake3.blake3(max_threads=blake3.blake3.AUTO)
    hasher.update_mmap(str(path))
    return "blake3:" + hasher.hexdigest()


def blake3_bytes(value: bytes) -> str:
    return "blake3:" + blake3.blake3(value).hexdigest()


def load_registry_model(repo_root: Path) -> dict:
    registry = json.loads((repo_root / REGISTRY_PATH).read_text(encoding="utf-8"))
    for model in registry["models"]:
        if model["model_id"] == MODEL_ID:
            return model
    raise SystemExit(f"{MODEL_ID} is missing from {REGISTRY_PATH}")


def verify_bundle(model_dir: Path, registry_model: dict) -> dict[str, str]:
    hashes = {}
    for file in registry_model["required_files"]:
        if file["role"] not in ("model", "tokenizer_vocab"):
            continue
        actual = blake3_file(model_dir / file["path"])
        require(actual == file["blake3"],
                f"{file['path']} BLAKE3 mismatch: expected {file['blake3']}, actual {actual}")
        hashes[file["path"]] = actual
    return hashes


def read_sequence_budget(upstream_dir: Path) -> dict:
    tokenizer_config = json.loads((upstream_dir / "tokenizer_config.json").read_text())
    sentence_config = json.loads((upstream_dir / "sentence_bert_config.json").read_text())
    model_config = json.loads((upstream_dir / "config.json").read_text())
    sources = {
        "tokenizer_config.model_max_length": tokenizer_config["model_max_length"],
        "sentence_bert_config.max_seq_length": sentence_config["max_seq_length"],
        "config.n_positions": model_config["n_positions"],
    }
    require(len(set(sources.values())) == 1,
            f"upstream sequence limits disagree: {sources}")
    return {
        "tokens": next(iter(sources.values())),
        "includes_special_tokens": True,
        "sources": sources,
        "config.max_trained_positions": model_config["max_trained_positions"],
        "config.rotary_scaling_factor": model_config["rotary_scaling_factor"],
        "config.rotary_emb_base": model_config["rotary_emb_base"],
    }


def build_inputs(tokenizer: Tokenizer, budget: int) -> list[tuple[str, str]]:
    sentence_tokens = len(tokenizer.encode(LENGTH_SENTENCE, add_special_tokens=False).ids)
    over_current = LENGTH_SENTENCE * (SVP_CURRENT_MAX_TOKENS // sentence_tokens + 1)
    over_budget = LENGTH_SENTENCE * (budget // sentence_tokens + 1)
    return FIXED_INPUTS + [
        ("over_current_svp_512_within_budget", over_current.strip()),
        ("over_reference_budget", over_budget.strip()),
    ]


def reference_vector(hidden: torch.Tensor, mask: torch.Tensor) -> torch.Tensor:
    mask = mask.unsqueeze(-1).to(hidden.dtype)
    pooled = (hidden * mask).sum(1) / torch.clamp(mask.sum(1), min=MEAN_POOL_MASK_FLOOR)
    pooled = F.layer_norm(pooled, normalized_shape=(pooled.shape[1],), eps=LAYER_NORM_EPS)
    return F.normalize(pooled, p=2, dim=1, eps=L2_EPS)[0]


def current_svp_vector(hidden: torch.Tensor, mask: torch.Tensor) -> torch.Tensor:
    mask = mask.unsqueeze(-1).to(hidden.dtype)
    pooled = (hidden * mask).sum(1) / torch.clamp(mask.sum(1), min=MEAN_POOL_MASK_FLOOR)
    return F.normalize(pooled, p=2, dim=1, eps=L2_EPS)[0]


class Runners:
    def __init__(self, onnx_path: Path, upstream_dir: Path) -> None:
        self.onnx = onnxruntime.InferenceSession(
            str(onnx_path), providers=["CPUExecutionProvider"])
        self.torch = AutoModel.from_pretrained(
            str(upstream_dir), trust_remote_code=True,
            code_revision=REFERENCE_CODE_REVISION, torch_dtype=torch.float32)
        self.torch.eval()

    def hidden(self, ids: list[int]) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor]:
        input_ids = np.asarray([ids], dtype=np.int64)
        mask = np.ones_like(input_ids)
        types = np.zeros_like(input_ids)
        onnx_hidden = self.onnx.run(["last_hidden_state"], {
            "input_ids": input_ids, "token_type_ids": types, "attention_mask": mask})[0]
        with torch.no_grad():
            torch_hidden = self.torch(
                input_ids=torch.from_numpy(input_ids),
                attention_mask=torch.from_numpy(mask),
                token_type_ids=torch.from_numpy(types)).last_hidden_state
        return torch.from_numpy(onnx_hidden), torch_hidden, torch.from_numpy(mask)


class Parity:
    def __init__(self) -> None:
        self.max_abs_diff = 0.0
        self.min_cosine = 1.0
        self.hidden_max_abs_diff = 0.0
        self.count = 0

    def add(self, onnx_vector, torch_vector, onnx_hidden, torch_hidden) -> None:
        self.max_abs_diff = max(self.max_abs_diff,
                                float((onnx_vector - torch_vector).abs().max()))
        self.min_cosine = min(self.min_cosine,
                              float(F.cosine_similarity(onnx_vector, torch_vector, dim=0)))
        self.hidden_max_abs_diff = max(self.hidden_max_abs_diff,
                                       float((onnx_hidden - torch_hidden).abs().max()))
        self.count += 1

    def report(self) -> dict:
        return {
            "sequences": self.count,
            "vector_max_abs_diff": self.max_abs_diff,
            "vector_min_cosine": self.min_cosine,
            "last_hidden_state_max_abs_diff": self.hidden_max_abs_diff,
        }


def package_versions() -> dict[str, str]:
    names = ["blake3", "einops", "huggingface-hub", "numpy", "onnxruntime",
             "safetensors", "tokenizers", "torch", "transformers"]
    return {name: importlib.metadata.version(name) for name in names}


def generate(args: argparse.Namespace) -> None:
    repo_root = args.repo_root.resolve()
    registry_model = load_registry_model(repo_root)
    bundle_hashes = verify_bundle(args.model_dir, registry_model)

    upstream_dir = Path(snapshot_download(
        registry_model["source_slug"], revision=registry_model["source_revision"],
        allow_patterns=UPSTREAM_FILES, local_dir=str(args.work_dir / "upstream")))
    upstream_hashes = {name: blake3_file(upstream_dir / name) for name in UPSTREAM_FILES}
    require(upstream_hashes["vocab.txt"] == bundle_hashes["vocab.txt"],
            "upstream vocab.txt differs from the pinned bundle vocabulary")

    tokenizer = Tokenizer.from_file(str(upstream_dir / "tokenizer.json"))
    tokenizer.no_truncation()
    tokenizer.no_padding()
    budget = read_sequence_budget(upstream_dir)
    budget_tokens = budget["tokens"]
    runners = Runners(args.model_dir / "model.onnx", upstream_dir)

    token_ids: list[int] = []
    masks: list[int] = []
    vectors: list[np.ndarray] = []
    parity = {name: Parity() for name in
              ("reference_document", "reference_query", "current_svp")}
    entries = []

    def store_sequence(encoding) -> dict:
        record = {"offset": len(token_ids), "length": len(encoding.ids)}
        token_ids.extend(encoding.ids)
        masks.extend(encoding.attention_mask)
        return record

    def store_vector(recipe: str, ids: list[int]) -> int:
        onnx_hidden, torch_hidden, mask = runners.hidden(ids)
        build = current_svp_vector if recipe == "current_svp" else reference_vector
        onnx_vector = build(onnx_hidden, mask)
        torch_vector = build(torch_hidden, mask)
        parity[recipe].add(onnx_vector, torch_vector, onnx_hidden, torch_hidden)
        vectors.append(onnx_vector.numpy().astype("<f4"))
        return len(vectors) - 1

    for input_id, text in build_inputs(tokenizer, budget_tokens):
        document = tokenizer.encode(DOCUMENT_PREFIX + text)
        query = tokenizer.encode(QUERY_PREFIX + text)
        unprefixed = tokenizer.encode(text)
        exceeds = max(len(document.ids), len(query.ids)) > budget_tokens
        current_ids = unprefixed.ids
        if len(current_ids) > SVP_CURRENT_MAX_TOKENS:
            keep = SVP_CURRENT_MAX_TOKENS - SPECIAL_TOKENS_PER_SEQUENCE
            current_ids = current_ids[:1 + keep] + current_ids[-1:]
        entries.append({
            "id": input_id,
            "text": text,
            "utf8_bytes": len(text.encode("utf-8")),
            "text_blake3": blake3_bytes(text.encode("utf-8")),
            "exceeds_budget": exceeds,
            "sequences": {
                "document": store_sequence(document),
                "query": store_sequence(query),
                "unprefixed": store_sequence(unprefixed),
            },
            "vectors": {
                "reference_document": None if exceeds else store_vector("reference_document", document.ids),
                "reference_query": None if exceeds else store_vector("reference_query", query.ids),
                "current_svp": store_vector("current_svp", current_ids),
            },
        })

    over = next(entry for entry in entries if entry["exceeds_budget"])
    over_document = over["sequences"]["document"]
    over_ids = token_ids[over_document["offset"]:over_document["offset"] + over_document["length"]]
    probe_ids = over_ids[:budget_tokens - 1] + over_ids[-1:]
    probe = Parity()
    onnx_hidden, torch_hidden, mask = runners.hidden(probe_ids)
    probe.add(reference_vector(onnx_hidden, mask), reference_vector(torch_hidden, mask),
              onnx_hidden, torch_hidden)

    output = repo_root / OUTPUT_DIR
    output.mkdir(parents=True, exist_ok=True)
    np.asarray(token_ids, dtype="<i4").tofile(output / "token_ids.i32")
    np.asarray(masks, dtype=np.uint8).tofile(output / "attention_mask.u8")
    np.stack(vectors).astype("<f4").tofile(output / "vectors.f32")

    tokenizer_json = json.loads((upstream_dir / "tokenizer.json").read_text())
    tokenizer_model = {key: value for key, value in tokenizer_json["model"].items()
                       if key != "vocab"}
    special_ids = {token: tokenizer.token_to_id(token)
                   for token in ("[CLS]", "[SEP]", "[PAD]", "[UNK]")}
    manifest = {
        "schema_version": SCHEMA_VERSION,
        "model": {
            "model_id": MODEL_ID,
            "model_bundle_id": registry_model["model_bundle_id"],
            "bundle_blake3": registry_model["bundle_blake3"],
            "source_slug": registry_model["source_slug"],
            "source_revision": registry_model["source_revision"],
            "files": bundle_hashes,
            "graph_inputs": [i.name for i in runners.onnx.get_inputs()],
            "graph_output": runners.onnx.get_outputs()[0].name,
            "graph_sequence_axis": runners.onnx.get_inputs()[0].shape[1],
        },
        "tokenizer": {
            "source_slug": registry_model["source_slug"],
            "revision": registry_model["source_revision"],
            "files": {name: upstream_hashes[name] for name in
                      ("tokenizer.json", "tokenizer_config.json", "vocab.txt")},
            "normalizer": tokenizer_json["normalizer"],
            "pre_tokenizer": tokenizer_json["pre_tokenizer"],
            "model": tokenizer_model,
            "special_token_ids": special_ids,
            "token_type_ids": "all zero",
        },
        "reference_model": {
            "weights_source_slug": registry_model["source_slug"],
            "weights_revision": registry_model["source_revision"],
            "weights_blake3": upstream_hashes["model.safetensors"],
            "config_blake3": upstream_hashes["config.json"],
            "code_repo": REFERENCE_CODE_REPO,
            "code_revision": REFERENCE_CODE_REVISION,
            "device": "cpu",
            "dtype": "float32",
        },
        "sequence_budget": budget,
        "generator": {
            "script": "scripts/generate-text-embedding-parity-fixture.py",
            "python": platform.python_version(),
            "packages": package_versions(),
            "onnx_execution_provider": "CPUExecutionProvider",
        },
        "recipes": {
            "reference_document": {
                "prefix": DOCUMENT_PREFIX,
                "sequence": "document",
                "steps": ["attention_mask_mean_pooling", "layer_norm_no_affine", "l2_normalize"],
                "mean_pool_mask_floor": MEAN_POOL_MASK_FLOOR,
                "layer_norm_eps": LAYER_NORM_EPS,
                "l2_eps": L2_EPS,
            },
            "reference_query": {
                "prefix": QUERY_PREFIX,
                "sequence": "query",
                "steps": ["attention_mask_mean_pooling", "layer_norm_no_affine", "l2_normalize"],
                "mean_pool_mask_floor": MEAN_POOL_MASK_FLOOR,
                "layer_norm_eps": LAYER_NORM_EPS,
                "l2_eps": L2_EPS,
            },
            "current_svp": {
                "prefix": "",
                "sequence": "unprefixed",
                "max_tokens": SVP_CURRENT_MAX_TOKENS,
                "truncation": "content truncated to max_tokens minus [CLS] and [SEP]",
                "steps": ["attention_mask_mean_pooling", "l2_normalize"],
                "tokens_from": "reference tokenizer",
            },
        },
        "over_budget_policy": "token sequences recorded in full; no reference vectors",
        "parity_with_upstream": {
            "comparison": "pinned ONNX graph vs upstream PyTorch model, same token IDs",
            "recipes": {name: value.report() for name, value in parity.items()},
            "budget_probe": {
                "input": over["id"],
                "tokens": len(probe_ids),
                "sequence": "first budget-1 document tokens then [SEP]",
                **probe.report(),
            },
        },
        "data_files": {
            "token_ids": {"path": "token_ids.i32", "dtype": "int32", "byte_order": "little",
                          "count": len(token_ids)},
            "attention_mask": {"path": "attention_mask.u8", "dtype": "uint8",
                               "count": len(masks)},
            "vectors": {"path": "vectors.f32", "dtype": "float32", "byte_order": "little",
                        "dimension": int(vectors[0].shape[0]), "count": len(vectors)},
        },
        "inputs": entries,
    }
    (output / "manifest.json").write_text(
        json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    json.dump(manifest["parity_with_upstream"], sys.stdout, indent=2)
    print()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model-dir", type=Path, required=True,
                        help="installed model_nomic_embed_text_v1_5 bundle directory")
    parser.add_argument("--work-dir", type=Path, required=True,
                        help="scratch directory for upstream downloads, outside the repository")
    parser.add_argument("--repo-root", type=Path, default=Path("."))
    generate(parser.parse_args())


if __name__ == "__main__":
    main()
