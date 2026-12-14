#!/usr/bin/env python3
# /// script
# requires-python = "==3.12.*"
# dependencies = [
#   "tokenizers==0.22.2",
# ]
# ///
"""Generate the Unicode tables of the text contract's BERT normalizer.

RC2 Section 5.10 (`nomic_text_v1_5_search_v1`) tokenizes with the upstream
BertNormalizer and BertPreTokenizer. Their character classes come from the
Unicode data compiled into the reference tokenizers library, which is older
than current Unicode in places, so every table is read from that library
itself, at the version the parity fixture was generated with
(packages/svp-vision/tests/fixtures/text_embedding_parity/manifest.json),
one code point at a time.

The reference normalizes in this order: clean (drop NUL, U+FFFD and other
control-like characters; turn whitespace into U+0020), pad CJK ideographs
with spaces, NFD, canonical ordering of combining marks, drop nonspacing
marks, lowercase. The pre-tokenizer then splits on whitespace and isolates
punctuation. src/bert_text_normalizer.cpp runs the same stages over these
tables. Before writing anything, this script runs that model in Python and
checks it against the reference on every code point, on every pair of
combining marks, and on random strings.

This is reference tooling, not a build dependency: the generated source is
checked in, and a normal build never runs Python.

    uv run packages/svp-vision/tools/generate_text_normalization_tables.py
"""

import argparse
import importlib.metadata
import random
import unicodedata
from pathlib import Path

from tokenizers.normalizers import NFD, BertNormalizer, Lowercase
from tokenizers.pre_tokenizers import BertPreTokenizer

TOKENIZERS_VERSION = "0.22.2"
OUTPUT = Path("packages/svp-vision/src/text_normalization_tables.cpp")

LAST_CODE_POINT = 0x10FFFF
SURROGATES = range(0xD800, 0xE000)

# Hangul syllables decompose algorithmically (Unicode Section 3.12), so the
# C++ normalizer computes them instead of listing 11,172 mappings. The
# script checks the reference agrees on every syllable.
HANGUL_S_BASE, HANGUL_L_BASE, HANGUL_V_BASE, HANGUL_T_BASE = 0xAC00, 0x1100, 0x1161, 0x11A7
HANGUL_V_COUNT, HANGUL_T_COUNT, HANGUL_S_COUNT = 21, 28, 11172

# Two combining marks old enough to be in every Unicode table, with the
# lowest and highest canonical classes, used to probe each mark's class.
LOWEST_CLASS_MARK = "̴"   # ccc 1
HIGHEST_CLASS_MARK = "ͅ"  # ccc 240

# Random strings for the multi-character check, and their seed.
FUZZ_STRINGS = 50000
FUZZ_MAX_LENGTH = 24
FUZZ_SEED = 510


def code_points():
    for code in range(LAST_CODE_POINT + 1):
        if code not in SURROGATES:
            yield code


def is_hangul_syllable(code: int) -> bool:
    return HANGUL_S_BASE <= code < HANGUL_S_BASE + HANGUL_S_COUNT


def hangul_decomposition(code: int) -> str:
    index = code - HANGUL_S_BASE
    lead = HANGUL_L_BASE + index // (HANGUL_V_COUNT * HANGUL_T_COUNT)
    vowel = HANGUL_V_BASE + (index % (HANGUL_V_COUNT * HANGUL_T_COUNT)) // HANGUL_T_COUNT
    tail = HANGUL_T_BASE + index % HANGUL_T_COUNT
    return chr(lead) + chr(vowel) + (chr(tail) if tail != HANGUL_T_BASE else "")


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(message)


class Reference:
    def __init__(self) -> None:
        self.full = BertNormalizer(clean_text=True, handle_chinese_chars=True,
                                   strip_accents=None, lowercase=True)
        self.clean = BertNormalizer(clean_text=True, handle_chinese_chars=False,
                                    strip_accents=False, lowercase=False)
        self.chinese = BertNormalizer(clean_text=False, handle_chinese_chars=True,
                                      strip_accents=False, lowercase=False)
        self.strip = BertNormalizer(clean_text=False, handle_chinese_chars=False,
                                    strip_accents=True, lowercase=False)
        self.nfd = NFD()
        self.lower = Lowercase()
        self.pre = BertPreTokenizer()

    def words(self, text: str) -> list[str]:
        return [word for word, _ in self.pre.pre_tokenize_str(self.full.normalize_str(text))]


class Tables:
    def __init__(self) -> None:
        self.removed: set[int] = set()
        self.cleaned_to_space: set[int] = set()
        self.cjk_isolated: set[int] = set()
        self.decompositions: dict[int, str] = {}
        self.canonical_classes: dict[int, int] = {}
        self.stripped: set[int] = set()
        self.lowercase: dict[int, str] = {}
        self.split_whitespace: set[int] = set()
        self.punctuation: set[int] = set()

    def decompose(self, code: int) -> str:
        if is_hangul_syllable(code):
            return hangul_decomposition(code)
        return self.decompositions.get(code, chr(code))

    def normalize(self, text: str) -> str:
        decomposed: list[str] = []
        for char in text:
            code = ord(char)
            if code in self.removed:
                continue
            if code in self.cleaned_to_space:
                decomposed.append(" ")
                continue
            isolated = code in self.cjk_isolated
            if isolated:
                decomposed.append(" ")
            decomposed.extend(self.decompose(code))
            if isolated:
                decomposed.append(" ")
        ordered = self.canonical_order(decomposed)
        return "".join(self.lowercase.get(ord(c), c) for c in ordered if ord(c) not in self.stripped)

    def canonical_order(self, chars: list[str]) -> list[str]:
        out: list[str] = []
        run: list[str] = []
        for char in chars:
            if self.canonical_classes.get(ord(char), 0) != 0:
                run.append(char)
                continue
            out.extend(sorted(run, key=lambda c: self.canonical_classes[ord(c)]))
            run = []
            out.append(char)
        out.extend(sorted(run, key=lambda c: self.canonical_classes[ord(c)]))
        return out

    def words(self, text: str) -> list[str]:
        words, current = [], []
        for char in self.normalize(text):
            code = ord(char)
            if code in self.split_whitespace or code in self.punctuation:
                if current:
                    words.append("".join(current))
                    current = []
                if code in self.punctuation:
                    words.append(char)
                continue
            current.append(char)
        if current:
            words.append("".join(current))
        return words


def read_tables(reference: Reference) -> Tables:
    tables = Tables()
    for code in code_points():
        char = chr(code)

        cleaned = reference.clean.normalize_str(char)
        if cleaned == "":
            tables.removed.add(code)
        elif cleaned == " ":
            tables.cleaned_to_space.add(code)
        else:
            require(cleaned == char, f"U+{code:04X} cleans to {cleaned!r}")

        isolated = reference.chinese.normalize_str(char)
        if isolated == f" {char} ":
            tables.cjk_isolated.add(code)
        else:
            require(isolated == char, f"U+{code:04X} CJK step gives {isolated!r}")

        decomposed = reference.nfd.normalize_str(char)
        if is_hangul_syllable(code):
            require(decomposed == hangul_decomposition(code),
                    f"U+{code:04X} is not the algorithmic Hangul decomposition")
        elif decomposed != char:
            tables.decompositions[code] = decomposed
        else:
            # Only characters NFD keeps reach the stripping step.
            stripped = reference.strip.normalize_str(char)
            if stripped == "":
                tables.stripped.add(code)
            else:
                require(stripped == char, f"U+{code:04X} strips to {stripped!r}")

        lowered = reference.lower.normalize_str(char)
        if lowered != char:
            tables.lowercase[code] = lowered

        split = [word for word, _ in reference.pre.pre_tokenize_str(f"a{char}a")]
        if split == ["a", "a"]:
            tables.split_whitespace.add(code)
        elif split == ["a", char, "a"]:
            tables.punctuation.add(code)
        else:
            require(split == [f"a{char}a"], f"U+{code:04X} pre-tokenizes as {split!r}")
    return tables


def read_canonical_classes(reference: Reference, tables: Tables) -> None:
    # Canonical classes never change once a character is assigned, so the
    # reference's class of a mark is this Python's class, or 0 when the
    # reference's older tables do not know the mark. A mark the reference
    # knows moves past the lowest-class mark or lets the highest-class mark
    # move past it.
    for code in code_points():
        python_class = unicodedata.combining(chr(code))
        if python_class == 0:
            continue
        char = chr(code)
        moves_past_lowest = reference.nfd.normalize_str("a" + char + LOWEST_CLASS_MARK) != \
            "a" + char + LOWEST_CLASS_MARK
        highest_moves_past = reference.nfd.normalize_str("a" + HIGHEST_CLASS_MARK + char) != \
            "a" + HIGHEST_CLASS_MARK + char
        if moves_past_lowest or highest_moves_past:
            tables.canonical_classes[code] = python_class


def check_every_code_point(reference: Reference, tables: Tables) -> None:
    for code in code_points():
        char = chr(code)
        require(tables.normalize(char) == reference.full.normalize_str(char),
                f"U+{code:04X} normalizes differently")
        require(tables.words(char) == reference.words(char),
                f"U+{code:04X} pre-tokenizes differently")


def check_mark_pairs(reference: Reference, tables: Tables) -> None:
    # A stable sort that orders every pair orders every run.
    marks = [chr(code) for code in code_points() if unicodedata.combining(chr(code)) != 0]
    for first in marks:
        for second in marks:
            text = "a" + first + second
            require(reference.full.normalize_str(text) == tables.normalize(text),
                    f"U+{ord(first):04X} U+{ord(second):04X} order differently")
    print(f"mark pairs: {len(marks) ** 2} checked")


def check_random_strings(reference: Reference, tables: Tables) -> None:
    marks = [code for code in code_points() if unicodedata.combining(chr(code)) != 0]
    pools = [
        list(range(0x20, 0x7F)),
        list(range(0xA0, 0x250)),
        list(range(0x370, 0x530)),
        list(range(0x600, 0x700)),
        list(range(0x900, 0x980)),
        list(range(0x1100, 0x1200)),
        list(range(0x1E00, 0x2000)),
        list(range(0x3000, 0x3100)),
        list(range(0x4E00, 0x4F00)),
        list(range(0xAC00, 0xAD00)),
        list(range(0xF900, 0xFB00)),
        list(range(0xFF00, 0xFFF0)),
        list(range(0x1F300, 0x1FB00)),
        marks,
        marks,
        sorted(tables.stripped)[:4000],
        [0x0, 0x7, 0x9, 0xA, 0xB, 0xD, 0x85, 0xAD, 0x34F, 0x200B, 0x200D, 0x2028,
         0xFE0F, 0xFFFD, 0x130, 0x1E9E],
    ]
    rng = random.Random(FUZZ_SEED)
    for _ in range(FUZZ_STRINGS):
        codes = []
        for _ in range(rng.randint(1, FUZZ_MAX_LENGTH)):
            if rng.random() < 0.05:
                code = rng.randint(0, LAST_CODE_POINT)
                while code in SURROGATES:
                    code = rng.randint(0, LAST_CODE_POINT)
            else:
                code = rng.choice(rng.choice(pools))
            codes.append(code)
        text = "".join(chr(code) for code in codes)
        require(tables.normalize(text) == reference.full.normalize_str(text),
                f"{text!r} normalizes differently")
        require(tables.words(text) == reference.words(text),
                f"{text!r} pre-tokenizes differently")
    print(f"random strings: {FUZZ_STRINGS} checked")


def ranges(codes) -> list[tuple[int, int]]:
    out: list[tuple[int, int]] = []
    for code in sorted(codes):
        if out and code == out[-1][1] + 1:
            out[-1] = (out[-1][0], code)
        else:
            out.append((code, code))
    return out


def range_array(name: str, codes) -> str:
    rows = "\n".join(f"    {{0x{first:04X}, 0x{last:04X}}}," for first, last in ranges(codes))
    return f"const CodePointRange {name}[] = {{\n{rows}\n}};\n"


def mapping_arrays(name: str, mappings: dict[int, str]) -> str:
    data: list[int] = []
    rows = []
    for code in sorted(mappings):
        value = mappings[code]
        rows.append(f"    {{0x{code:04X}, {len(data)}, {len(value)}}},")
        data.extend(ord(c) for c in value)
    values = "\n".join("    " + ", ".join(f"0x{v:04X}" for v in data[i:i + 8]) + ","
                       for i in range(0, len(data), 8))
    return (f"const char32_t {name}Data[] = {{\n{values}\n}};\n\n"
            f"const CodePointMapping {name}[] = {{\n" + "\n".join(rows) + "\n};\n")


def emit(tables: Tables) -> str:
    classes = "\n".join(f"    {{0x{code:04X}, {value}}},"
                        for code, value in sorted(tables.canonical_classes.items()))
    return f"""\
// Generated by packages/svp-vision/tools/generate_text_normalization_tables.py
// from tokenizers {TOKENIZERS_VERSION}. Do not edit by hand.

#include "text_normalization_tables.hpp"

namespace svp::vision::detail {{
namespace {{

{range_array("kRemoved", tables.removed)}
{range_array("kCleanedToSpace", tables.cleaned_to_space)}
{range_array("kCjkIsolated", tables.cjk_isolated)}
{mapping_arrays("kDecompositions", tables.decompositions)}
const CanonicalClass kCanonicalClasses[] = {{
{classes}
}};

{range_array("kStripped", tables.stripped)}
{mapping_arrays("kLowercase", tables.lowercase)}
{range_array("kSplitWhitespace", tables.split_whitespace)}
{range_array("kPunctuation", tables.punctuation)}
}}  // namespace

const NormalizationTables& normalization_tables() {{
  static const NormalizationTables kTables{{
      .removed = kRemoved,
      .cleaned_to_space = kCleanedToSpace,
      .cjk_isolated = kCjkIsolated,
      .decompositions = kDecompositions,
      .decomposition_data = kDecompositionsData,
      .canonical_classes = kCanonicalClasses,
      .stripped = kStripped,
      .lowercase = kLowercase,
      .lowercase_data = kLowercaseData,
      .split_whitespace = kSplitWhitespace,
      .punctuation = kPunctuation,
  }};
  return kTables;
}}

}}  // namespace svp::vision::detail
"""


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--repo-root", type=Path, default=Path("."))
    args = parser.parse_args()
    require(importlib.metadata.version("tokenizers") == TOKENIZERS_VERSION,
            f"tokenizers {TOKENIZERS_VERSION} is required")

    reference = Reference()
    tables = read_tables(reference)
    read_canonical_classes(reference, tables)
    check_every_code_point(reference, tables)
    check_mark_pairs(reference, tables)
    check_random_strings(reference, tables)

    (args.repo_root / OUTPUT).write_text(emit(tables), encoding="utf-8")
    print(f"removed {len(ranges(tables.removed))} ranges, "
          f"cleaned to space {len(ranges(tables.cleaned_to_space))}, "
          f"cjk {len(ranges(tables.cjk_isolated))}, "
          f"decompositions {len(tables.decompositions)}, "
          f"canonical classes {len(tables.canonical_classes)}, "
          f"stripped {len(ranges(tables.stripped))}, lowercase {len(tables.lowercase)}, "
          f"split whitespace {len(ranges(tables.split_whitespace))}, "
          f"punctuation {len(ranges(tables.punctuation))}")


if __name__ == "__main__":
    main()
