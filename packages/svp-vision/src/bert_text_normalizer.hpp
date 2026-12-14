#pragma once

// The text contract's normalizer and pre-tokenizer (RC2 §5.10 item 1,
// `nomic_text_v1_5_search_v1`): the upstream BertNormalizer (clean text, pad
// CJK ideographs, NFD, drop nonspacing marks, lowercase) and
// BertPreTokenizer (split on whitespace, isolate punctuation), over the
// reference tokenizer's own Unicode tables (text_normalization_tables.hpp).

#include <string>
#include <string_view>
#include <vector>

namespace svp::vision::detail {

// The words WordPiece receives, in order, as code points. Bytes that are not
// valid UTF-8 decode to U+FFFD, which cleaning drops, as the reference drops
// that character.
[[nodiscard]] std::vector<std::u32string> bert_pre_tokenized_words(std::string_view utf8);

// One code point as UTF-8.
void append_utf8(std::string& out, char32_t code_point);

}  // namespace svp::vision::detail
