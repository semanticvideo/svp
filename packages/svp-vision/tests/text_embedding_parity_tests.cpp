// Parity of the text contract (RC2 §5.10, `nomic_text_v1_5_search_v1`)
// with the reference fixture (argv[1], tests/fixtures/text_embedding_parity,
// written by scripts/generate-text-embedding-parity-fixture.py from the
// upstream tokenizer and model):
//
//   1. Every fixture sequence, prefixed or not and including the one over
//      the usable length, tokenizes to the reference token IDs, with the
//      reference all-ones attention mask.
//   2. Every reference vector, document and query, is reproduced within the
//      RC2 §5.16.2 embedding cosine and at unit length within
//      embedding_unit_norm_tolerance.
//   3. An input over the usable length is embedded as contiguous segments
//      combined by token count. A model input at the usable length peaked at
//      about 19 GB of memory footprint on ONNX Runtime CPU, so this check
//      runs only with SVP_TEXT_EMBEDDING_OVERFLOW_TEST=1; the segment and
//      combination policy is checked without a model in
//      text_embedding_transform_tests.cpp.
//   4. With the pinned vocabulary, words longer than the contract's limit in
//      characters become [UNK] in every script, and special-token names in
//      the text stay text.
//
// argv[2] is spec/registries/reference-model-set.json. Needs the model cache
// (SVP_MODEL_CACHE_ROOT, or the default cache) with the pinned Nomic Embed
// Text bundle; prints "Skipping:" otherwise.

#include "svp/models/cache.hpp"
#include "svp/models/manifest.hpp"
#include "svp/models/reference_model_set.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/models/runtime.hpp"
#include "svp/package/embedding_vector_validity.hpp"
#include "svp/vision/text_embedding_work.hpp"
#include "svp/vision/text_tokenizer.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace vision = svp::vision;
using Json = nlohmann::json;

constexpr svp::models::OrtThreadCounts kTestThreads{.intra_op = 2, .inter_op = 1};

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    std::exit(1);
  }
}

template <typename Value>
std::vector<Value> read_values(const fs::path& path, std::size_t count) {
  std::ifstream input(path, std::ios::binary);
  std::vector<Value> values(count);
  input.read(reinterpret_cast<char*>(values.data()),
             static_cast<std::streamsize>(count * sizeof(Value)));
  require(input.gcount() == static_cast<std::streamsize>(count * sizeof(Value)) &&
              input.peek() == std::char_traits<char>::eof(),
          path.filename().string() + " has the manifest's count");
  return values;
}

// RC2 §5.16.2 "Embeddings": the least cosine similarity of corresponding
// vectors, from the profile registry, its one owner. The validator's
// EquivalenceProfile is checked against the same file.
double embedding_cosine_min(const fs::path& equivalence_profile) {
  std::ifstream input(equivalence_profile);
  return Json::parse(input)
      .at("rules")
      .at("embeddings")
      .at("cosine_similarity_min")
      .get<double>();
}

struct Fixture {
  Json manifest;
  std::vector<std::int32_t> token_ids;
  std::vector<std::uint8_t> attention_mask;
  std::vector<float> vectors;
  std::uint32_t dimension = 0;

  std::vector<std::int64_t> sequence(const Json& input, const std::string& role) const {
    const Json& range = input.at("sequences").at(role);
    const auto first = range.at("offset").get<std::size_t>();
    const auto length = range.at("length").get<std::size_t>();
    return {token_ids.begin() + static_cast<std::ptrdiff_t>(first),
            token_ids.begin() + static_cast<std::ptrdiff_t>(first + length)};
  }

  std::vector<std::uint8_t> mask(const Json& input, const std::string& role) const {
    const Json& range = input.at("sequences").at(role);
    const auto first = range.at("offset").get<std::size_t>();
    const auto length = range.at("length").get<std::size_t>();
    return {attention_mask.begin() + static_cast<std::ptrdiff_t>(first),
            attention_mask.begin() + static_cast<std::ptrdiff_t>(first + length)};
  }

  std::optional<std::vector<float>> vector(const Json& input, const std::string& recipe) const {
    const Json& index = input.at("vectors").at(recipe);
    if (index.is_null()) return std::nullopt;
    const auto first = index.get<std::size_t>() * dimension;
    return std::vector<float>(vectors.begin() + static_cast<std::ptrdiff_t>(first),
                              vectors.begin() + static_cast<std::ptrdiff_t>(first + dimension));
  }
};

Fixture load_fixture(const fs::path& dir) {
  Fixture fixture;
  std::ifstream input(dir / "manifest.json");
  fixture.manifest = Json::parse(input);
  const Json& files = fixture.manifest.at("data_files");
  fixture.dimension = files.at("vectors").at("dimension").get<std::uint32_t>();
  fixture.token_ids = read_values<std::int32_t>(dir / files.at("token_ids").at("path").get<std::string>(),
                                                files.at("token_ids").at("count").get<std::size_t>());
  fixture.attention_mask =
      read_values<std::uint8_t>(dir / files.at("attention_mask").at("path").get<std::string>(),
                                files.at("attention_mask").at("count").get<std::size_t>());
  fixture.vectors = read_values<float>(
      dir / files.at("vectors").at("path").get<std::string>(),
      files.at("vectors").at("count").get<std::size_t>() * fixture.dimension);
  return fixture;
}

const svp::models::EmbeddingContract& text_contract(const svp::models::ReferenceModelSet& set) {
  for (const auto& model : set.models) {
    for (const auto& contract : model.embedding_contracts) {
      if (contract.preprocessing_id == vision::kTextEmbeddingPreprocessingId) return contract;
    }
  }
  require(false, "the reference model set has the text contract");
  std::abort();
}

// The model input the contract builds for `text` in one segment.
std::vector<std::int64_t> model_input(const vision::WordPieceTokenizer& tokenizer,
                                      std::string_view prefix, std::string_view text) {
  std::vector<std::int64_t> ids = {tokenizer.cls_id()};
  for (const auto id : tokenizer.encode(prefix)) ids.push_back(id);
  for (const auto id : tokenizer.encode(text)) ids.push_back(id);
  ids.push_back(tokenizer.sep_id());
  return ids;
}

double dot(const std::vector<float>& left, const std::vector<float>& right) {
  double sum = 0.0;
  for (std::size_t d = 0; d < left.size(); ++d) sum += static_cast<double>(left[d]) * right[d];
  return sum;
}

double cosine(const std::vector<float>& left, const std::vector<float>& right) {
  return dot(left, right) / std::sqrt(dot(left, left) * dot(right, right));
}

// --- 1. token parity -----------------------------------------------------------

void test_token_parity(const Fixture& fixture, const vision::WordPieceTokenizer& tokenizer) {
  const std::vector<std::pair<std::string, std::string_view>> roles = {
      {"document", vision::kSearchDocumentPrefix},
      {"query", vision::kSearchQueryPrefix},
      {"unprefixed", std::string_view()}};
  std::size_t sequences = 0;
  for (const Json& input : fixture.manifest.at("inputs")) {
    const auto text = input.at("text").get<std::string>();
    for (const auto& [role, prefix] : roles) {
      const std::vector<std::int64_t> ids = model_input(tokenizer, prefix, text);
      require(ids == fixture.sequence(input, role),
              input.at("id").get<std::string>() + " " + role + " token IDs match the reference");
      require(fixture.mask(input, role) == std::vector<std::uint8_t>(ids.size(), 1),
              input.at("id").get<std::string>() + " " + role + " attention mask is all ones");
      ++sequences;
    }
  }
  std::cout << "token parity: " << sequences << " sequences identical\n";
}

void test_contract_tokens(const vision::WordPieceTokenizer& tokenizer,
                          const svp::models::EmbeddingContract& contract) {
  const Json& input = contract.input;
  const auto prefix_tokens = input.at("prefix_token_count").get<std::size_t>();
  require(tokenizer.encode(vision::kSearchDocumentPrefix).size() == prefix_tokens &&
              tokenizer.encode(vision::kSearchQueryPrefix).size() == prefix_tokens,
          "each prefix is the contract's token count");
  const Json& special = input.at("special_token_ids");
  require(tokenizer.cls_id() == special.at("cls").get<std::int64_t>() &&
              tokenizer.sep_id() == special.at("sep").get<std::int64_t>() &&
              tokenizer.unk_id() == special.at("unk").get<std::int64_t>(),
          "special token IDs are the contract's");
}

// --- 2. vector parity ----------------------------------------------------------

void test_vector_parity(const Fixture& fixture, const svp::models::OnnxSession& session,
                        const vision::WordPieceTokenizer& tokenizer, double cosine_min) {
  const double norm_tolerance = svp::package::embedding_unit_norm_tolerance(fixture.dimension);
  const std::vector<std::pair<std::string, vision::TextEmbeddingRole>> recipes = {
      {"reference_document", vision::TextEmbeddingRole::search_document},
      {"reference_query", vision::TextEmbeddingRole::search_query}};
  double worst_cosine = 1.0;
  double worst_norm_error = 0.0;
  std::size_t compared = 0;
  for (const Json& input : fixture.manifest.at("inputs")) {
    const auto id = input.at("id").get<std::string>();
    for (const auto& [recipe, role] : recipes) {
      const std::optional<std::vector<float>> expected = fixture.vector(input, recipe);
      if (!expected) continue;
      const vision::TextEmbeddingOutcome outcome = vision::embed_text(
          session, tokenizer, id, input.at("text").get<std::string>(), role, fixture.dimension);
      require(outcome.error.empty(), id + " " + recipe + " embeds");
      const auto check = svp::package::check_embedding_vector(outcome.vector, fixture.dimension);
      require(check.defect == svp::package::EmbeddingVectorDefect::none,
              id + " " + recipe + " is a valid stored vector");
      const double similarity = cosine(outcome.vector, *expected);
      require(similarity >= cosine_min, id + " " + recipe + " matches the reference");
      worst_cosine = std::min(worst_cosine, similarity);
      worst_norm_error = std::max(worst_norm_error, std::abs(check.norm - 1.0));
      ++compared;
    }
  }
  require(worst_norm_error <= norm_tolerance, "every vector is unit length");
  std::cout << std::setprecision(10) << "vector parity: " << compared
            << " vectors, worst cosine " << worst_cosine << ", worst |norm - 1| "
            << worst_norm_error << " (tolerance " << norm_tolerance << ")\n";
}

// --- 3. overflow ---------------------------------------------------------------

void test_overflow(const Fixture& fixture, const svp::models::OnnxSession& session,
                   const vision::WordPieceTokenizer& tokenizer) {
  for (const Json& input : fixture.manifest.at("inputs")) {
    if (!input.at("exceeds_budget").get<bool>()) continue;
    const auto id = input.at("id").get<std::string>();
    const auto text = input.at("text").get<std::string>();
    const std::vector<std::int64_t> prefix = tokenizer.encode(vision::kSearchDocumentPrefix);
    const std::vector<std::int64_t> content = tokenizer.encode(text);
    const std::size_t capacity = vision::kTextEmbeddingMaxSequenceTokens - prefix.size() -
                                 vision::kTextEmbeddingSpecialTokenCount;
    const auto segments = vision::plan_text_embedding_segments(content.size(), capacity);
    require(segments.size() > 1, id + " needs more than one model input");

    // Each segment run on its own, then combined by the contract's rule,
    // is what embed_text returns for the whole input.
    std::vector<std::vector<float>> vectors;
    std::vector<std::size_t> counts;
    for (const auto& segment : segments) {
      std::vector<std::int64_t> ids = {tokenizer.cls_id()};
      ids.insert(ids.end(), prefix.begin(), prefix.end());
      ids.insert(ids.end(), content.begin() + static_cast<std::ptrdiff_t>(segment.first),
                 content.begin() + static_cast<std::ptrdiff_t>(segment.first + segment.count));
      ids.push_back(tokenizer.sep_id());
      require(ids.size() <= vision::kTextEmbeddingMaxSequenceTokens,
              "a segment fits the usable length");
      const std::vector<std::int64_t> types(ids.size(), 0);
      const std::vector<std::int64_t> mask(ids.size(), 1);
      const auto output =
          session.run_text_embedding(ids.data(), types.data(), mask.data(), 1, ids.size());
      vectors.push_back(vision::pool_text_embedding(output.data, mask, fixture.dimension));
      counts.push_back(segment.count);
    }
    std::vector<double> expected(fixture.dimension, 0.0);
    double norm = 0.0;
    for (std::size_t s = 0; s < vectors.size(); ++s) {
      for (std::uint32_t d = 0; d < fixture.dimension; ++d) {
        expected[d] += static_cast<double>(counts[s]) * vectors[s][d];
      }
    }
    for (const double value : expected) norm += value * value;

    const vision::TextEmbeddingOutcome outcome = vision::embed_text(
        session, tokenizer, id, text, vision::TextEmbeddingRole::search_document,
        fixture.dimension);
    require(outcome.error.empty(), id + " embeds");
    require(svp::package::check_embedding_vector(outcome.vector, fixture.dimension).defect ==
                svp::package::EmbeddingVectorDefect::none,
            id + " is a valid stored vector");
    double worst = 0.0;
    for (std::uint32_t d = 0; d < fixture.dimension; ++d) {
      worst = std::max(worst, std::abs(outcome.vector[d] - expected[d] / std::sqrt(norm)));
    }
    // Float32 output of double arithmetic over the same model outputs.
    constexpr double kFloatResultTolerance = 1e-6;
    require(worst < kFloatResultTolerance, id + " is the token-weighted segment combination");
    std::cout << "overflow: " << id << " " << content.size() << " content tokens in "
              << segments.size() << " segments\n";
  }
}

// --- 4. vocabulary policies ----------------------------------------------------

std::string repeated(const std::string& letter, std::size_t count) {
  std::string out;
  for (std::size_t i = 0; i < count; ++i) out += letter;
  return out;
}

void test_word_length_limit(const vision::WordPieceTokenizer& tokenizer) {
  // Letters from scripts of one, two and three UTF-8 bytes. A letter counts
  // when it and its continuation piece are in the vocabulary, so a word of
  // it within the limit tokenizes without [UNK].
  const std::vector<std::vector<std::string>> scripts = {
      {"a", "e", "k", "s"}, {"д", "о", "к"}, {"α", "ο", "κ"}, {"ก", "ข", "ค"}};
  const std::vector<std::int64_t> unk = {tokenizer.unk_id()};
  for (const auto& letters : scripts) {
    std::size_t checked = 0;
    for (const std::string& letter : letters) {
      const auto pair = tokenizer.encode(letter + letter);
      if (std::find(pair.begin(), pair.end(), tokenizer.unk_id()) != pair.end()) continue;
      const auto at_limit =
          tokenizer.encode(repeated(letter, vision::kWordPieceMaxInputCharsPerWord));
      require(std::find(at_limit.begin(), at_limit.end(), tokenizer.unk_id()) == at_limit.end(),
              "a word at the character limit is not [UNK]");
      require(tokenizer.encode(repeated(letter, vision::kWordPieceMaxInputCharsPerWord + 1)) == unk,
              "a word over the character limit is one [UNK]");
      ++checked;
    }
    require(checked > 0, "each script has a letter to check");
  }
}

void test_special_token_names_are_text(const vision::WordPieceTokenizer& tokenizer) {
  for (const std::string name : {"CLS", "SEP", "UNK", "PAD", "MASK"}) {
    std::vector<std::int64_t> expected = tokenizer.encode("[");
    for (const auto id : tokenizer.encode(name)) expected.push_back(id);
    for (const auto id : tokenizer.encode("]")) expected.push_back(id);
    require(tokenizer.encode("[" + name + "]") == expected,
            "a special token's name in the text is tokenized as text");
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::cerr << "usage: svp-vision-text-embedding-parity-tests <fixture dir> "
                 "<reference-model-set.json> <equivalence-profile.json>\n";
    return 2;
  }
  const Fixture fixture = load_fixture(argv[1]);
  const auto registry = svp::models::load_reference_model_set(argv[2]);

  const char* cache_override = std::getenv("SVP_MODEL_CACHE_ROOT");
  const fs::path cache = cache_override != nullptr && cache_override[0] != '\0'
                             ? fs::path(cache_override)
                             : svp::models::model_cache_root();
  const fs::path bundle = cache / svp::models::kNomicEmbedTextV15ModelId;
  if (!fs::exists(bundle / "model.svpmodel.json")) {
    std::cout << "Skipping: no " << svp::models::kNomicEmbedTextV15ModelId << " bundle in "
              << cache << "\n";
    return 0;
  }
  const auto manifest = svp::models::load_model_bundle_manifest(bundle / "model.svpmodel.json");
  require(manifest.model_bundle_id ==
                  fixture.manifest.at("model").at("model_bundle_id").get<std::string>() &&
              "blake3:" + manifest.bundle_blake3.hex_value() ==
                  fixture.manifest.at("model").at("bundle_blake3").get<std::string>(),
          "the cached bundle is the fixture's bundle");

  vision::WordPieceTokenizer tokenizer;
  for (const auto& file : manifest.files) {
    if (file.role == "tokenizer_vocab") require(tokenizer.load(bundle / file.path), "vocabulary");
  }
  require(tokenizer.is_loaded(), "the bundle has a vocabulary");

  test_contract_tokens(tokenizer, text_contract(registry));
  test_token_parity(fixture, tokenizer);
  test_word_length_limit(tokenizer);
  test_special_token_names_are_text(tokenizer);

  svp::models::OnnxSessionOptions options;
  options.execution_provider = "cpu";
  options.threads = kTestThreads;
  const auto session = svp::models::OnnxSession::load(manifest, bundle, options);
  test_vector_parity(fixture, session, tokenizer, embedding_cosine_min(argv[3]));
  const char* overflow = std::getenv("SVP_TEXT_EMBEDDING_OVERFLOW_TEST");
  if (overflow != nullptr && std::string(overflow) == "1") {
    test_overflow(fixture, session, tokenizer);
  } else {
    std::cout << "overflow: not run (SVP_TEXT_EMBEDDING_OVERFLOW_TEST=1 runs it)\n";
  }
  std::cout << "text embedding parity tests passed\n";
  return 0;
}
