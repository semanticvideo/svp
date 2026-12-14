#pragma once

// The text contract's tokenizer (RC2 §5.10 item 1,
// `nomic_text_v1_5_search_v1`): the upstream BERT normalizer and
// pre-tokenizer, then greedy longest-match-first WordPiece over the pinned
// `tokenizer_vocab` file. Text is never parsed for special tokens: a literal
// "[SEP]" in the text is ordinary text.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace svp::vision {

// A word with more Unicode characters than this becomes the single token
// [UNK] (the contract's `max_input_chars_per_word`, counted in characters,
// not UTF-8 bytes).
inline constexpr std::size_t kWordPieceMaxInputCharsPerWord = 100;
// Marks a WordPiece that continues a word (the contract's
// `continuing_subword_prefix`).
inline constexpr std::string_view kWordPieceContinuingSubwordPrefix = "##";

class WordPieceTokenizer {
 public:
  // Reads one token per line; the line number is the token ID. False when
  // the file cannot be read or lacks [CLS], [SEP] or [UNK].
  [[nodiscard]] bool load(const std::filesystem::path& vocab_path);

  [[nodiscard]] bool is_loaded() const { return !vocab_.empty(); }

  // The token IDs of `text`, without special tokens.
  [[nodiscard]] std::vector<std::int64_t> encode(std::string_view text) const;

  [[nodiscard]] std::int64_t cls_id() const { return cls_id_; }
  [[nodiscard]] std::int64_t sep_id() const { return sep_id_; }
  [[nodiscard]] std::int64_t unk_id() const { return unk_id_; }

 private:
  std::unordered_map<std::string, std::int64_t> vocab_;
  std::int64_t cls_id_ = -1;
  std::int64_t sep_id_ = -1;
  std::int64_t unk_id_ = -1;

  void append_word_pieces(const std::u32string& word, std::vector<std::int64_t>& ids) const;
};

}  // namespace svp::vision
