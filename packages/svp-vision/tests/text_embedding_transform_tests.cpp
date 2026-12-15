// Policy checks of the text contract's transform (RC2 §5.10,
// `nomic_text_v1_5_search_v1`) that need no model or vocabulary:
//
//   1. The constants this implementation runs on equal the contract values
//      the reference model set records (argv[1] is
//      spec/registries/reference-model-set.json).
//   2. Overflow segments are contiguous, non-overlapping, cover every
//      content token once, and fill every model input but the last.
//   3. Pooling is attention-mask mean pooling, layer normalization without
//      affine parameters, then L2 normalization.
//   4. Segment vectors combine weighted by token count, then L2-normalize;
//      one segment is used as it is.
//   5. Pre-tokenization drops bytes that are not UTF-8 the way it drops
//      U+FFFD, and isolates every CJK ideograph.

#include "bert_text_normalizer.hpp"
#include "utf8_code_points.hpp"

#include "svp/models/reference_model_set.hpp"
#include "svp/vision/text_embedding_work.hpp"
#include "svp/vision/text_tokenizer.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace vision = svp::vision;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    std::exit(1);
  }
}

// --- 1. contract constants ---------------------------------------------------

const svp::models::EmbeddingContract& text_contract(const svp::models::ReferenceModelSet& set) {
  for (const auto& model : set.models) {
    for (const auto& contract : model.embedding_contracts) {
      if (contract.preprocessing_id == vision::kTextEmbeddingPreprocessingId) return contract;
    }
  }
  throw std::runtime_error("the reference model set has no text contract");
}

void test_constants_match_the_registry(const char* registry_path) {
  const auto set = svp::models::load_reference_model_set(registry_path);
  const auto& contract = text_contract(set);
  const auto& input = contract.input;
  const auto& post = contract.postprocessing;
  require(contract.modality == "text", "the contract is the text contract");
  require(input.at("document_prefix") == vision::kSearchDocumentPrefix, "document prefix");
  require(input.at("query_prefix") == vision::kSearchQueryPrefix, "query prefix");
  require(input.at("max_sequence_tokens").get<std::size_t>() ==
              vision::kTextEmbeddingMaxSequenceTokens,
          "usable sequence length");
  require(input.at("special_token_count").get<std::size_t>() ==
              vision::kTextEmbeddingSpecialTokenCount,
          "special tokens per model input");
  require(input.at("max_input_chars_per_word").get<std::size_t>() ==
              vision::kWordPieceMaxInputCharsPerWord,
          "longest word before [UNK]");
  require(input.at("word_length_unit") == "unicode_character", "word length counts characters");
  require(input.at("continuing_subword_prefix") == vision::kWordPieceContinuingSubwordPrefix,
          "continuing subword prefix");
  require(input.at("overflow") == "contiguous_segments_token_count_weighted", "overflow policy");
  require(post.at("steps") == nlohmann::json::array({"attention_mask_mean_pooling",
                                                     "layer_norm_no_affine", "l2_normalize"}),
          "postprocessing steps");
  require(post.at("mean_pool_mask_floor").get<double>() == vision::kTextEmbeddingMeanPoolMaskFloor,
          "pooling mask floor");
  require(post.at("layer_norm_eps").get<double>() == vision::kTextEmbeddingLayerNormEpsilon,
          "layer norm epsilon");
  require(post.at("l2_eps").get<double>() == vision::kTextEmbeddingL2Epsilon, "L2 epsilon");
  require(contract.output.normalization == "l2", "output normalization");
}

// --- 2. overflow segments ----------------------------------------------------

void test_segments_cover_every_token_once() {
  // Small capacities, and one of the contract's scale.
  const std::size_t large_capacity =
      vision::kTextEmbeddingMaxSequenceTokens - vision::kTextEmbeddingSpecialTokenCount;
  for (const std::size_t capacity : {std::size_t{1}, std::size_t{2}, std::size_t{3},
                                     std::size_t{7}, large_capacity}) {
    for (const std::size_t content :
         {std::size_t{0}, std::size_t{1}, capacity - 1, capacity, capacity + 1, 2 * capacity,
          2 * capacity + 1, 5 * capacity + 3}) {
      const auto segments = vision::plan_text_embedding_segments(content, capacity);
      const std::size_t expected_segments =
          content == 0 ? 1 : (content + capacity - 1) / capacity;
      require(segments.size() == expected_segments, "one segment per capacity of content");
      std::size_t next = 0;
      for (std::size_t index = 0; index < segments.size(); ++index) {
        require(segments[index].first == next, "segments are contiguous and in token order");
        require(segments[index].count <= capacity, "a segment fits one model input");
        if (index + 1 < segments.size()) {
          require(segments[index].count == capacity, "only the last segment is short");
        }
        next += segments[index].count;
      }
      require(next == content, "every content token is in exactly one segment");
      require(content == 0 || segments.back().count > 0, "no empty trailing segment");
    }
  }
  bool threw = false;
  try {
    (void)vision::plan_text_embedding_segments(1, 0);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  require(threw, "a zero capacity is rejected");
}

// --- 3. pooling ----------------------------------------------------------------

// Deterministic values in [-2, 2).
std::vector<float> synthetic_hidden_state(std::size_t tokens, std::uint32_t dim,
                                          std::uint32_t seed) {
  std::vector<float> values(tokens * dim);
  std::uint32_t state = seed;
  for (float& value : values) {
    state = state * 1664525u + 1013904223u;
    value = static_cast<float>(state >> 8) / static_cast<float>(1u << 24) * 4.0f - 2.0f;
  }
  return values;
}

std::vector<double> expected_pooling(const std::vector<float>& hidden,
                                     const std::vector<std::int64_t>& mask, std::uint32_t dim) {
  std::vector<double> mean(dim, 0.0);
  double count = 0.0;
  for (std::size_t token = 0; token < mask.size(); ++token) {
    if (mask[token] == 0) continue;
    count += 1.0;
    for (std::uint32_t d = 0; d < dim; ++d) mean[d] += hidden[token * dim + d];
  }
  for (double& value : mean) value /= count;
  double average = 0.0;
  for (const double value : mean) average += value / dim;
  double variance = 0.0;
  for (const double value : mean) variance += (value - average) * (value - average) / dim;
  double norm = 0.0;
  for (double& value : mean) {
    value = (value - average) / std::sqrt(variance + vision::kTextEmbeddingLayerNormEpsilon);
    norm += value * value;
  }
  for (double& value : mean) value /= std::sqrt(norm);
  return mean;
}

double max_difference(const std::vector<float>& actual, const std::vector<double>& expected) {
  double worst = 0.0;
  for (std::size_t d = 0; d < actual.size(); ++d) {
    worst = std::max(worst, std::abs(actual[d] - expected[d]));
  }
  return worst;
}

double l2_norm(const std::vector<float>& vector) {
  double sum = 0.0;
  for (const float value : vector) sum += static_cast<double>(value) * value;
  return std::sqrt(sum);
}

// Float32 output of double arithmetic: each component is within a few float
// ulps of the exact value.
constexpr double kFloatResultTolerance = 1e-6;

void test_pooling_recipe() {
  constexpr std::uint32_t kDim = 16;
  for (const std::size_t tokens : {std::size_t{1}, std::size_t{2}, std::size_t{9}}) {
    const std::vector<float> hidden = synthetic_hidden_state(tokens, kDim, 7u + tokens);
    std::vector<std::int64_t> mask(tokens, 1);
    for (std::size_t token = 1; token < tokens; token += 3) mask[token] = 0;
    const std::vector<float> pooled = vision::pool_text_embedding(hidden, mask, kDim);
    require(pooled.size() == kDim, "pooling keeps the dimension");
    require(max_difference(pooled, expected_pooling(hidden, mask, kDim)) < kFloatResultTolerance,
            "pooling is masked mean, layer norm, L2");
    require(std::abs(l2_norm(pooled) - 1.0) < kFloatResultTolerance, "pooling ends unit length");

    // Masked rows do not count, whatever they hold.
    std::vector<float> changed = hidden;
    for (std::size_t token = 0; token < tokens; ++token) {
      if (mask[token] != 0) continue;
      for (std::uint32_t d = 0; d < kDim; ++d) changed[token * kDim + d] += 100.0f;
    }
    require(max_difference(vision::pool_text_embedding(changed, mask, kDim),
                           expected_pooling(hidden, mask, kDim)) < kFloatResultTolerance,
            "masked tokens are not pooled");

    // Layer norm without affine parameters: a positive scale and a common
    // offset of the pooled vector leave the result unchanged.
    std::vector<float> affine = hidden;
    for (float& value : affine) value = value * 3.0f + 5.0f;
    require(max_difference(vision::pool_text_embedding(affine, mask, kDim),
                           expected_pooling(hidden, mask, kDim)) < 1e-5,
            "layer norm has no learned scale or bias");
  }
}

// --- 4. segment combination ----------------------------------------------------

void test_segment_combination() {
  constexpr std::uint32_t kDim = 8;
  const std::vector<std::int64_t> three_tokens(3, 1);
  const std::vector<std::int64_t> two_tokens(2, 1);
  const std::vector<float> first =
      vision::pool_text_embedding(synthetic_hidden_state(3, kDim, 11u), three_tokens, kDim);
  const std::vector<float> second =
      vision::pool_text_embedding(synthetic_hidden_state(2, kDim, 23u), two_tokens, kDim);

  const std::vector<std::size_t> one = {5};
  require(vision::combine_text_embedding_segments({first}, one) == first,
          "one segment's vector is used as it is");

  // Equal, front-heavy and back-heavy weights.
  for (const auto& counts : {std::vector<std::size_t>{1, 1}, std::vector<std::size_t>{1000, 7},
                             std::vector<std::size_t>{3, 9000}}) {
    const std::vector<float> combined =
        vision::combine_text_embedding_segments({first, second}, counts);
    std::vector<double> expected(kDim);
    double norm = 0.0;
    for (std::uint32_t d = 0; d < kDim; ++d) {
      expected[d] = static_cast<double>(counts[0]) * first[d] +
                    static_cast<double>(counts[1]) * second[d];
      norm += expected[d] * expected[d];
    }
    for (double& value : expected) value /= std::sqrt(norm);
    require(max_difference(combined, expected) < kFloatResultTolerance,
            "segments combine weighted by token count");
    require(std::abs(l2_norm(combined) - 1.0) < kFloatResultTolerance,
            "the combination is L2-normalized");
  }

  bool threw = false;
  try {
    const std::vector<std::size_t> counts = {1};
    (void)vision::combine_text_embedding_segments({first, second}, counts);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  require(threw, "every segment needs a token count");
}

// --- 5. pre-tokenization -------------------------------------------------------

void test_invalid_utf8_is_dropped_like_replacement_characters() {
  const std::string left = "abc";
  const std::string right = "def";
  const auto expected = svp::vision::detail::bert_pre_tokenized_words(left + right);
  require(expected == svp::vision::detail::bert_pre_tokenized_words(left + "\xEF\xBF\xBD" + right),
          "U+FFFD is dropped");
  for (const std::string invalid :
       {std::string("\x80"), std::string("\xC3"), std::string("\xC0\xAF"),
        std::string("\xE0\x80\xAF"), std::string("\xED\xA0\x80"), std::string("\xF4\x90\x80\x80"),
        std::string("\xF8\x88\x80\x80\x80"), std::string("\xFF")}) {
    require(svp::vision::detail::bert_pre_tokenized_words(left + invalid + right) == expected,
            "bytes that are not UTF-8 are dropped");
  }
}

void test_cjk_ideographs_are_words_of_their_own() {
  // CJK Unified Ideographs, sampled across the block.
  constexpr char32_t kFirst = 0x4E00;
  constexpr char32_t kLast = 0x9FFF;
  constexpr char32_t kStride = 0x1F;
  std::string text;
  std::size_t count = 0;
  for (char32_t code_point = kFirst; code_point <= kLast; code_point += kStride) {
    svp::vision::detail::append_utf8(text, code_point);
    ++count;
  }
  const auto words = svp::vision::detail::bert_pre_tokenized_words(text);
  require(words.size() == count, "each ideograph is one word");
  for (const auto& word : words) require(word.size() == 1, "an ideograph word is one character");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: svp-vision-text-embedding-transform-tests <reference-model-set.json>\n";
    return 2;
  }
  test_constants_match_the_registry(argv[1]);
  test_segments_cover_every_token_once();
  test_pooling_recipe();
  test_segment_combination();
  test_invalid_utf8_is_dropped_like_replacement_characters();
  test_cjk_ideographs_are_words_of_their_own();
  std::cout << "text embedding transform tests passed\n";
  return 0;
}
