// The text contract's tokenizer (RC2 §5.10 item 1,
// `nomic_text_v1_5_search_v1`) without a model: a word list this test writes
// stands in for the pinned vocabulary, so the rules run everywhere.
//
//   1. The normalizer stages give the reference tokenizer's words on
//      representative inputs: accents, CJK, combining marks and their
//      canonical order, control and zero-width characters, whitespace,
//      punctuation, case, Hangul. The expected words were read from the
//      reference tokenizer (tokenizers 0.22.2) for these inputs.
//   2. WordPiece's word limit counts characters, not UTF-8 bytes, in one-,
//      two- and three-byte scripts, and an unmatched remainder makes the
//      whole word [UNK].
//   3. Special-token names in the text stay text.
//   4. Each task prefix tokenizes to the contract's prefix token count.
//
// argv[1] is spec/registries/reference-model-set.json.

#include "bert_text_normalizer.hpp"
#include "utf8_code_points.hpp"

#include "svp/models/reference_model_set.hpp"
#include "svp/vision/text_embedding_work.hpp"
#include "svp/vision/text_tokenizer.hpp"

#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace vision = svp::vision;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    std::exit(1);
  }
}

struct WordList {
  fs::path dir;
  fs::path path;
  std::map<std::string, std::int64_t> ids;

  explicit WordList(const std::vector<std::string>& words) {
    std::string pattern = (fs::temp_directory_path() / "svp-text-tokenizer-XXXXXX").string();
    require(::mkdtemp(pattern.data()) != nullptr, "mkdtemp");
    dir = pattern;
    path = dir / "vocab.txt";
    std::ofstream out(path);
    for (std::size_t index = 0; index < words.size(); ++index) {
      out << words[index] << "\n";
      ids[words[index]] = static_cast<std::int64_t>(index);
    }
  }
  ~WordList() {
    std::error_code ignored;
    fs::remove_all(dir, ignored);
  }

  std::int64_t id(const std::string& word) const { return ids.at(word); }
};

// Letters of one, two and three UTF-8 bytes, each with its continuation
// piece, so a word of one letter repeated tokenizes without [UNK].
const std::vector<std::string> kLetters = {"a", "\u0434", "\u0E01"};

std::vector<std::string> test_words() {
  std::vector<std::string> words = {"[PAD]", "[UNK]", "[CLS]", "[SEP]", "[MASK]",
                                    "search", "_", "document", "query", ":",
                                    "[", "]", "cls", "sep", "unk", "pad", "mask",
                                    "cafe", "hello", ",", "\u4ECA", "\u5929"};
  for (const std::string& letter : kLetters) {
    words.push_back(letter);
    words.push_back(std::string(vision::kWordPieceContinuingSubwordPrefix) + letter);
  }
  return words;
}

std::string repeated(const std::string& letter, std::size_t count) {
  std::string out;
  for (std::size_t i = 0; i < count; ++i) out += letter;
  return out;
}

// --- 1. normalizer stages ------------------------------------------------------

void test_normalizer_stages() {
  using namespace std::string_literals;
  struct Case {
    std::string text;
    std::vector<std::u32string> words;
    std::string what;
  };
  const std::vector<Case> cases = {
      {"Caf\u00E9 Cr\u00E8me", {U"cafe", U"creme"}, "precomposed accents are stripped"},
      {"Cafe\u0301 Cre\u0300me", {U"cafe", U"creme"}, "decomposed accents are stripped"},
      {"\u00C5ngstr\u00F6m \u00D8resund Stra\u00DFe",
       {U"angstrom", U"\u00F8resund", U"stra\u00DFe"},
       "letters without a decomposition keep their form"},
      {"\u4ECA\u5929\u5929\u6C14", {U"\u4ECA", U"\u5929", U"\u5929", U"\u6C14"},
       "each CJK ideograph is a word"},
      {"a\u0301\u0316b", {U"ab"}, "nonspacing marks are dropped"},
      {"a\u08D4\u1B44", {U"a\u1B44\u08D4"}, "surviving marks take canonical order"},
      {"a\u08D4\u034F\u1B44", {U"a\u08D4\u1B44"},
       "a dropped starter mark still blocks reordering"},
      {"line\0one\u0007two\u200Bthree"s, {U"lineonetwothree"},
       "control and zero-width characters are dropped"},
      {"non\u00A0breaking\u3000space\ttab\nline", {U"non", U"breaking", U"space", U"tab", U"line"},
       "Unicode whitespace splits words"},
      {"hello,world!(x)", {U"hello", U",", U"world", U"!", U"(", U"x", U")"},
       "punctuation is a word of its own"},
      {"\u039F\u0394\u039F\u03A3 \u041F\u0440\u0438\u0432\u0435\u0442",
       {U"\u03BF\u03B4\u03BF\u03C3", U"\u043F\u0440\u0438\u0432\u0435\u0442"},
       "Greek and Cyrillic are lowercased letter by letter"},
      {"\uC11C\uC6B8", {U"\u1109\u1165\u110B\u116E\u11AF"}, "Hangul syllables decompose to jamo"},
      {"\uFF21\uFF22\uFF23\uFF11\uFF12\uFF13", {U"\uFF41\uFF42\uFF43\uFF11\uFF12\uFF13"},
       "fullwidth forms are lowercased, not folded"},
      {"\u0130stanbul", {U"istanbul"}, "dotted capital I strips, then lowercases"},
  };
  for (const Case& test : cases) {
    require(vision::detail::bert_pre_tokenized_words(test.text) == test.words, test.what);
  }
}

// --- 2. word length and unmatched words --------------------------------------

void test_word_length_counts_characters(const vision::WordPieceTokenizer& tokenizer,
                                        const WordList& list) {
  const std::vector<std::int64_t> unk = {tokenizer.unk_id()};
  for (const std::string& letter : kLetters) {
    const std::string at_limit = repeated(letter, vision::kWordPieceMaxInputCharsPerWord);
    std::vector<std::int64_t> expected = {list.id(letter)};
    expected.resize(vision::kWordPieceMaxInputCharsPerWord,
                    list.id(std::string(vision::kWordPieceContinuingSubwordPrefix) + letter));
    require(tokenizer.encode(at_limit) == expected,
            "a word at the character limit is its pieces, whatever its byte length");
    require(tokenizer.encode(repeated(letter, vision::kWordPieceMaxInputCharsPerWord + 1)) == unk,
            "a word over the character limit is one [UNK]");
  }
  require(repeated(kLetters[1], vision::kWordPieceMaxInputCharsPerWord).size() >
              vision::kWordPieceMaxInputCharsPerWord,
          "the multi-byte word at the limit is over the limit in bytes");

  // "a" matches, the continuation "q" does not: the whole word is [UNK].
  require(tokenizer.encode("aq") == unk, "a word with an unmatched remainder is one [UNK]");
}

// --- 3. special-token names ------------------------------------------------------

void test_special_token_names_are_text(const vision::WordPieceTokenizer& tokenizer,
                                       const WordList& list) {
  for (const std::string name : {"CLS", "SEP", "UNK", "PAD", "MASK"}) {
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const std::vector<std::int64_t> expected = {list.id("["), list.id(lower), list.id("]")};
    require(tokenizer.encode("[" + name + "]") == expected,
            "a special token's name in the text is tokenized as text");
  }
}

// --- 4. prefixes -----------------------------------------------------------------

void test_prefixes(const vision::WordPieceTokenizer& tokenizer, const WordList& list,
                   const char* registry_path) {
  const auto set = svp::models::load_reference_model_set(registry_path);
  std::size_t prefix_tokens = 0;
  for (const auto& model : set.models) {
    for (const auto& contract : model.embedding_contracts) {
      if (contract.preprocessing_id == vision::kTextEmbeddingPreprocessingId) {
        prefix_tokens = contract.input.at("prefix_token_count").get<std::size_t>();
      }
    }
  }
  const std::vector<std::int64_t> document = {list.id("search"), list.id("_"),
                                              list.id("document"), list.id(":")};
  const std::vector<std::int64_t> query = {list.id("search"), list.id("_"), list.id("query"),
                                           list.id(":")};
  require(tokenizer.encode(vision::kSearchDocumentPrefix) == document &&
              tokenizer.encode(vision::kSearchQueryPrefix) == query,
          "task prefixes split at the underscore and colon");
  require(document.size() == prefix_tokens && query.size() == prefix_tokens,
          "each prefix is the contract's prefix token count");
  require(tokenizer.encode(vision::text_embedding_prefix(vision::TextEmbeddingRole::search_query)) ==
              query,
          "the query role uses the query prefix");

  // A prefix ends in whitespace, so prefix and text tokenize independently.
  const std::string text = "Caf\u00E9, \u4ECA\u5929 hello";
  std::vector<std::int64_t> joined = tokenizer.encode(vision::kSearchDocumentPrefix);
  for (const auto id : tokenizer.encode(text)) joined.push_back(id);
  require(tokenizer.encode(std::string(vision::kSearchDocumentPrefix) + text) == joined,
          "prefixed text is the prefix's tokens then the text's");
  const std::vector<std::int64_t> text_ids = {list.id("cafe"), list.id(","), list.id("\u4ECA"),
                                              list.id("\u5929"), list.id("hello")};
  require(tokenizer.encode(text) == text_ids, "normalized words map to their pieces");
}

void test_word_list_needs_special_tokens() {
  const WordList incomplete({"[PAD]", "[CLS]", "[SEP]", "hello"});
  vision::WordPieceTokenizer tokenizer;
  require(!tokenizer.load(incomplete.path), "a word list without [UNK] is refused");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: svp-vision-text-tokenizer-tests <reference-model-set.json>\n";
    return 2;
  }
  test_normalizer_stages();

  const WordList list(test_words());
  vision::WordPieceTokenizer tokenizer;
  require(tokenizer.load(list.path), "the word list loads");
  require(tokenizer.cls_id() == list.id("[CLS]") && tokenizer.sep_id() == list.id("[SEP]") &&
              tokenizer.unk_id() == list.id("[UNK]"),
          "special tokens are found by name");
  test_word_length_counts_characters(tokenizer, list);
  test_special_token_names_are_text(tokenizer, list);
  test_prefixes(tokenizer, list, argv[1]);
  test_word_list_needs_special_tokens();
  std::cout << "text tokenizer tests passed\n";
  return 0;
}
