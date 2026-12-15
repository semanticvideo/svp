#include "svp/vision/text_tokenizer.hpp"

#include "bert_text_normalizer.hpp"
#include "utf8_code_points.hpp"

#include <fstream>

namespace svp::vision {
namespace {

// Vocabulary entries of the special tokens the contract uses.
constexpr std::string_view kClsToken = "[CLS]";
constexpr std::string_view kSepToken = "[SEP]";
constexpr std::string_view kUnkToken = "[UNK]";

std::string utf8_of(const std::u32string& code_points, std::size_t first, std::size_t last) {
  std::string out;
  for (std::size_t index = first; index < last; ++index) {
    detail::append_utf8(out, code_points[index]);
  }
  return out;
}

}  // namespace

bool WordPieceTokenizer::load(const std::filesystem::path& vocab_path) {
  std::ifstream input(vocab_path);
  if (!input) {
    return false;
  }
  vocab_.clear();
  cls_id_ = sep_id_ = unk_id_ = -1;
  std::string line;
  std::int64_t index = 0;
  while (std::getline(input, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line == kClsToken) cls_id_ = index;
    if (line == kSepToken) sep_id_ = index;
    if (line == kUnkToken) unk_id_ = index;
    vocab_.emplace(std::move(line), index);
    ++index;
  }
  if (cls_id_ < 0 || sep_id_ < 0 || unk_id_ < 0) {
    vocab_.clear();
  }
  return !vocab_.empty();
}

void WordPieceTokenizer::append_word_pieces(const std::u32string& word,
                                            std::vector<std::int64_t>& ids) const {
  if (word.size() > kWordPieceMaxInputCharsPerWord) {
    ids.push_back(unk_id_);
    return;
  }
  // Greedy longest match first; a word with any unmatched remainder is
  // [UNK] as a whole.
  std::vector<std::int64_t> pieces;
  std::size_t start = 0;
  while (start < word.size()) {
    std::int64_t match = -1;
    std::size_t end = word.size();
    for (; end > start; --end) {
      std::string candidate =
          start > 0 ? std::string(kWordPieceContinuingSubwordPrefix) : std::string();
      candidate += utf8_of(word, start, end);
      if (const auto it = vocab_.find(candidate); it != vocab_.end()) {
        match = it->second;
        break;
      }
    }
    if (match < 0) {
      ids.push_back(unk_id_);
      return;
    }
    pieces.push_back(match);
    start = end;
  }
  ids.insert(ids.end(), pieces.begin(), pieces.end());
}

std::vector<std::int64_t> WordPieceTokenizer::encode(std::string_view text) const {
  std::vector<std::int64_t> ids;
  for (const std::u32string& word : detail::bert_pre_tokenized_words(text)) {
    append_word_pieces(word, ids);
  }
  return ids;
}

}  // namespace svp::vision
