#pragma once

// The Unicode tables of the text contract's BERT normalizer (RC2 §5.10,
// `nomic_text_v1_5_search_v1`), read code point by code point from the
// reference tokenizer the parity fixture was generated with. The data lives
// in text_normalization_tables.cpp, written by
// tools/generate_text_normalization_tables.py; bert_text_normalizer.cpp runs
// the stages over them.

#include <cstdint>
#include <span>

namespace svp::vision::detail {

// Inclusive, sorted, non-overlapping.
struct CodePointRange {
  char32_t first = 0;
  char32_t last = 0;
};

// `code_point` maps to `length` values starting at `offset` in the matching
// data array. Sorted by code point.
struct CodePointMapping {
  char32_t code_point = 0;
  std::uint16_t offset = 0;
  std::uint8_t length = 0;
};

// A nonzero canonical combining class the reference's NFD orders by. Sorted
// by code point; absent means class 0.
struct CanonicalClass {
  char32_t code_point = 0;
  std::uint8_t value = 0;
};

struct NormalizationTables {
  // Cleaning: dropped (NUL, U+FFFD and control-like characters).
  std::span<const CodePointRange> removed;
  // Cleaning: replaced by U+0020.
  std::span<const CodePointRange> cleaned_to_space;
  // Padded with U+0020 on both sides (CJK ideographs).
  std::span<const CodePointRange> cjk_isolated;
  // NFD, except Hangul syllables, which decompose algorithmically.
  std::span<const CodePointMapping> decompositions;
  std::span<const char32_t> decomposition_data;
  std::span<const CanonicalClass> canonical_classes;
  // Accent stripping: dropped after NFD (nonspacing marks).
  std::span<const CodePointRange> stripped;
  std::span<const CodePointMapping> lowercase;
  std::span<const char32_t> lowercase_data;
  // Pre-tokenization: split points that are dropped, and characters that
  // become words of their own.
  std::span<const CodePointRange> split_whitespace;
  std::span<const CodePointRange> punctuation;
};

[[nodiscard]] const NormalizationTables& normalization_tables();

}  // namespace svp::vision::detail
