#include "bert_text_normalizer.hpp"

#include "text_normalization_tables.hpp"

#include <algorithm>
#include <cstdint>

namespace svp::vision::detail {
namespace {

// Unicode Section 3.12, conjoining jamo behavior: the algorithmic
// decomposition of precomposed Hangul syllables.
constexpr char32_t kHangulSyllableBase = 0xAC00;
constexpr char32_t kHangulLeadBase = 0x1100;
constexpr char32_t kHangulVowelBase = 0x1161;
constexpr char32_t kHangulTailBase = 0x11A7;
constexpr char32_t kHangulVowelCount = 21;
constexpr char32_t kHangulTailCount = 28;
constexpr char32_t kHangulSyllableCount = 11172;

constexpr char32_t kSpace = U' ';
constexpr char32_t kReplacementCharacter = 0xFFFD;
constexpr char32_t kLastCodePoint = 0x10FFFF;

bool in_ranges(std::span<const CodePointRange> ranges, char32_t code_point) {
  const auto it = std::upper_bound(
      ranges.begin(), ranges.end(), code_point,
      [](char32_t value, const CodePointRange& range) { return value < range.first; });
  return it != ranges.begin() && code_point <= std::prev(it)->last;
}

const CodePointMapping* find_mapping(std::span<const CodePointMapping> mappings,
                                     char32_t code_point) {
  const auto it = std::lower_bound(
      mappings.begin(), mappings.end(), code_point,
      [](const CodePointMapping& mapping, char32_t value) { return mapping.code_point < value; });
  return it != mappings.end() && it->code_point == code_point ? &*it : nullptr;
}

std::uint8_t canonical_class(std::span<const CanonicalClass> classes, char32_t code_point) {
  const auto it = std::lower_bound(
      classes.begin(), classes.end(), code_point,
      [](const CanonicalClass& entry, char32_t value) { return entry.code_point < value; });
  return it != classes.end() && it->code_point == code_point ? it->value : 0;
}

// The next code point of `utf8` at `index`, advancing `index`. A byte that
// does not start a well-formed sequence (RFC 3629: no overlong forms, no
// surrogates, nothing past U+10FFFF) decodes to U+FFFD and advances one byte.
char32_t decode_next(std::string_view utf8, std::size_t& index) {
  const auto byte = [&](std::size_t at) { return static_cast<std::uint8_t>(utf8[at]); };
  const std::uint8_t lead = byte(index);
  std::size_t length = 0;
  char32_t value = 0;
  char32_t minimum = 0;
  if (lead < 0x80) {
    ++index;
    return lead;
  } else if ((lead & 0xE0) == 0xC0) {
    length = 2;
    value = lead & 0x1F;
    minimum = 0x80;
  } else if ((lead & 0xF0) == 0xE0) {
    length = 3;
    value = lead & 0x0F;
    minimum = 0x800;
  } else if ((lead & 0xF8) == 0xF0) {
    length = 4;
    value = lead & 0x07;
    minimum = 0x10000;
  } else {
    ++index;
    return kReplacementCharacter;
  }
  if (index + length > utf8.size()) {
    ++index;
    return kReplacementCharacter;
  }
  for (std::size_t offset = 1; offset < length; ++offset) {
    const std::uint8_t continuation = byte(index + offset);
    if ((continuation & 0xC0) != 0x80) {
      ++index;
      return kReplacementCharacter;
    }
    value = (value << 6) | (continuation & 0x3F);
  }
  if (value < minimum || value > kLastCodePoint || (value >= 0xD800 && value <= 0xDFFF)) {
    ++index;
    return kReplacementCharacter;
  }
  index += length;
  return value;
}

void append_decomposition(std::u32string& out, const NormalizationTables& tables,
                          char32_t code_point) {
  if (code_point >= kHangulSyllableBase &&
      code_point < kHangulSyllableBase + kHangulSyllableCount) {
    const char32_t index = code_point - kHangulSyllableBase;
    out.push_back(kHangulLeadBase + index / (kHangulVowelCount * kHangulTailCount));
    out.push_back(kHangulVowelBase +
                  (index % (kHangulVowelCount * kHangulTailCount)) / kHangulTailCount);
    if (const char32_t tail = index % kHangulTailCount; tail != 0) {
      out.push_back(kHangulTailBase + tail);
    }
    return;
  }
  if (const CodePointMapping* mapping = find_mapping(tables.decompositions, code_point)) {
    const auto values = tables.decomposition_data.subspan(mapping->offset, mapping->length);
    out.append(values.begin(), values.end());
    return;
  }
  out.push_back(code_point);
}

// Clean, pad CJK ideographs, NFD.
std::u32string clean_and_decompose(std::string_view utf8, const NormalizationTables& tables) {
  std::u32string out;
  out.reserve(utf8.size());
  for (std::size_t index = 0; index < utf8.size();) {
    const char32_t code_point = decode_next(utf8, index);
    if (in_ranges(tables.removed, code_point)) continue;
    if (in_ranges(tables.cleaned_to_space, code_point)) {
      out.push_back(kSpace);
      continue;
    }
    const bool isolated = in_ranges(tables.cjk_isolated, code_point);
    if (isolated) out.push_back(kSpace);
    append_decomposition(out, tables, code_point);
    if (isolated) out.push_back(kSpace);
  }
  return out;
}

// NFD's canonical ordering: each run of nonzero-class marks is stably sorted
// by class.
void canonical_order(std::u32string& text, const NormalizationTables& tables) {
  const auto by_class = [&](char32_t left, char32_t right) {
    return canonical_class(tables.canonical_classes, left) <
           canonical_class(tables.canonical_classes, right);
  };
  std::size_t run_start = 0;
  for (std::size_t index = 0; index <= text.size(); ++index) {
    if (index < text.size() && canonical_class(tables.canonical_classes, text[index]) != 0) {
      continue;
    }
    if (index - run_start > 1) {
      std::stable_sort(text.begin() + static_cast<std::ptrdiff_t>(run_start),
                       text.begin() + static_cast<std::ptrdiff_t>(index), by_class);
    }
    run_start = index + 1;
  }
}

// Drop nonspacing marks, then lowercase.
std::u32string strip_and_lowercase(const std::u32string& text, const NormalizationTables& tables) {
  std::u32string out;
  out.reserve(text.size());
  for (const char32_t code_point : text) {
    if (in_ranges(tables.stripped, code_point)) continue;
    if (const CodePointMapping* mapping = find_mapping(tables.lowercase, code_point)) {
      const auto values = tables.lowercase_data.subspan(mapping->offset, mapping->length);
      out.append(values.begin(), values.end());
    } else {
      out.push_back(code_point);
    }
  }
  return out;
}

}  // namespace

std::vector<std::u32string> bert_pre_tokenized_words(std::string_view utf8) {
  const NormalizationTables& tables = normalization_tables();
  std::u32string normalized = clean_and_decompose(utf8, tables);
  canonical_order(normalized, tables);
  normalized = strip_and_lowercase(normalized, tables);

  std::vector<std::u32string> words;
  std::u32string current;
  for (const char32_t code_point : normalized) {
    const bool punctuation = in_ranges(tables.punctuation, code_point);
    if (!punctuation && !in_ranges(tables.split_whitespace, code_point)) {
      current.push_back(code_point);
      continue;
    }
    if (!current.empty()) {
      words.push_back(std::move(current));
      current.clear();
    }
    if (punctuation) words.push_back(std::u32string(1, code_point));
  }
  if (!current.empty()) words.push_back(std::move(current));
  return words;
}

void append_utf8(std::string& out, char32_t code_point) {
  if (code_point < 0x80) {
    out.push_back(static_cast<char>(code_point));
  } else if (code_point < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (code_point >> 6)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else if (code_point < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (code_point >> 12)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (code_point >> 18)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  }
}

}  // namespace svp::vision::detail
