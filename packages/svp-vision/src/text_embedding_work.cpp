#include "svp/vision/text_embedding_work.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <stdexcept>

namespace svp::vision {
namespace {

TextEmbeddingOutcome failed(std::string blocker) {
  TextEmbeddingOutcome outcome;
  outcome.error = std::move(blocker);
  return outcome;
}

// Divides by the L2 norm, floored at the contract's epsilon.
std::vector<float> l2_normalized(const std::vector<double>& values) {
  double sum_of_squares = 0.0;
  for (const double value : values) sum_of_squares += value * value;
  const double norm = std::max(std::sqrt(sum_of_squares), kTextEmbeddingL2Epsilon);
  std::vector<float> out(values.size());
  for (std::size_t index = 0; index < values.size(); ++index) {
    out[index] = static_cast<float>(values[index] / norm);
  }
  return out;
}

bool finite_and_nonzero(const std::vector<float>& vector) {
  bool nonzero = false;
  for (const float value : vector) {
    if (!std::isfinite(value)) return false;
    nonzero = nonzero || value != 0.0f;
  }
  return nonzero;
}

// Why `output` is not one sequence of `seq_len` rows of `embedding_dim`
// values; empty when it is.
std::string hidden_state_problem(const svp::models::TextEmbeddingOutput& output,
                                 std::size_t seq_len, std::uint32_t embedding_dim) {
  if (output.shape.size() != 3) {
    return "expected rank-3 output, got rank " + std::to_string(output.shape.size());
  }
  for (std::size_t axis = 0; axis < 3; ++axis) {
    if (output.shape[axis] <= 0) {
      return "dimension " + std::to_string(axis) + " is not positive, got " +
             std::to_string(output.shape[axis]);
    }
  }
  if (output.shape[0] != 1) {
    return "expected batch 1, got " + std::to_string(output.shape[0]);
  }
  const auto out_seq_len = static_cast<std::size_t>(output.shape[1]);
  const auto out_dim = static_cast<std::size_t>(output.shape[2]);
  if (output.data.size() != out_seq_len * out_dim) {
    return "shape implies " + std::to_string(out_seq_len * out_dim) + " elements, got " +
           std::to_string(output.data.size());
  }
  if (out_dim != embedding_dim) {
    return "expected dimension " + std::to_string(embedding_dim) + ", got " +
           std::to_string(out_dim);
  }
  if (out_seq_len != seq_len) {
    return "expected sequence length " + std::to_string(seq_len) + ", got " +
           std::to_string(out_seq_len);
  }
  return {};
}

}  // namespace

std::string_view text_embedding_prefix(TextEmbeddingRole role) {
  return role == TextEmbeddingRole::search_query ? kSearchQueryPrefix : kSearchDocumentPrefix;
}

std::vector<TextEmbeddingSegment> plan_text_embedding_segments(std::size_t content_tokens,
                                                               std::size_t capacity) {
  if (capacity == 0) {
    throw std::invalid_argument("text embedding segments need a nonzero capacity");
  }
  std::vector<TextEmbeddingSegment> segments;
  std::size_t first = 0;
  do {
    const std::size_t count = std::min(capacity, content_tokens - first);
    segments.push_back({.first = first, .count = count});
    first += count;
  } while (first < content_tokens);
  return segments;
}

std::vector<float> pool_text_embedding(std::span<const float> last_hidden_state,
                                       std::span<const std::int64_t> attention_mask,
                                       std::uint32_t embedding_dim) {
  std::vector<double> pooled(embedding_dim, 0.0);
  double mask_sum = 0.0;
  for (std::size_t token = 0; token < attention_mask.size(); ++token) {
    if (attention_mask[token] == 0) continue;
    mask_sum += static_cast<double>(attention_mask[token]);
    const auto row = last_hidden_state.subspan(token * embedding_dim, embedding_dim);
    for (std::uint32_t d = 0; d < embedding_dim; ++d) {
      pooled[d] += static_cast<double>(attention_mask[token]) * row[d];
    }
  }
  const double divisor = std::max(mask_sum, kTextEmbeddingMeanPoolMaskFloor);
  double mean = 0.0;
  for (double& value : pooled) {
    value /= divisor;
    mean += value;
  }
  mean /= static_cast<double>(embedding_dim);
  double variance = 0.0;
  for (const double value : pooled) variance += (value - mean) * (value - mean);
  variance /= static_cast<double>(embedding_dim);
  const double scale = 1.0 / std::sqrt(variance + kTextEmbeddingLayerNormEpsilon);
  for (double& value : pooled) value = (value - mean) * scale;
  return l2_normalized(pooled);
}

std::vector<float> combine_text_embedding_segments(const std::vector<std::vector<float>>& vectors,
                                                   std::span<const std::size_t> token_counts) {
  if (vectors.empty() || vectors.size() != token_counts.size()) {
    throw std::invalid_argument("text embedding segments need one token count per vector");
  }
  if (vectors.size() == 1) {
    return vectors.front();
  }
  std::vector<double> sum(vectors.front().size(), 0.0);
  for (std::size_t segment = 0; segment < vectors.size(); ++segment) {
    if (vectors[segment].size() != sum.size()) {
      throw std::invalid_argument("text embedding segment vectors differ in size");
    }
    const auto weight = static_cast<double>(token_counts[segment]);
    for (std::size_t d = 0; d < sum.size(); ++d) {
      sum[d] += weight * vectors[segment][d];
    }
  }
  return l2_normalized(sum);
}

TextEmbeddingOutcome embed_text(const svp::models::OnnxSession& session,
                                const WordPieceTokenizer& tokenizer, std::string_view id,
                                std::string_view text, TextEmbeddingRole role,
                                std::uint32_t embedding_dim) {
  const std::string item_id(id);
  const std::vector<std::int64_t> prefix = tokenizer.encode(text_embedding_prefix(role));
  const std::vector<std::int64_t> content = tokenizer.encode(text);
  if (prefix.size() + kTextEmbeddingSpecialTokenCount >= kTextEmbeddingMaxSequenceTokens) {
    return failed("Text embedding prefix leaves no room for content for " + item_id);
  }
  const std::size_t capacity =
      kTextEmbeddingMaxSequenceTokens - prefix.size() - kTextEmbeddingSpecialTokenCount;

  std::vector<std::vector<float>> vectors;
  std::vector<std::size_t> token_counts;
  for (const TextEmbeddingSegment& segment :
       plan_text_embedding_segments(content.size(), capacity)) {
    std::vector<std::int64_t> input_ids;
    input_ids.reserve(segment.count + prefix.size() + kTextEmbeddingSpecialTokenCount);
    input_ids.push_back(tokenizer.cls_id());
    input_ids.insert(input_ids.end(), prefix.begin(), prefix.end());
    const auto first = content.begin() + static_cast<std::ptrdiff_t>(segment.first);
    input_ids.insert(input_ids.end(), first, first + static_cast<std::ptrdiff_t>(segment.count));
    input_ids.push_back(tokenizer.sep_id());
    const std::vector<std::int64_t> token_type_ids(input_ids.size(), 0);
    const std::vector<std::int64_t> attention_mask(input_ids.size(), 1);

    svp::models::TextEmbeddingOutput output;
    try {
      output = session.run_text_embedding(input_ids.data(), token_type_ids.data(),
                                          attention_mask.data(), 1, input_ids.size());
    } catch (const std::exception& e) {
      return failed("ONNX text embedding inference failed for " + item_id + ": " + e.what());
    }
    if (const std::string problem = hidden_state_problem(output, input_ids.size(), embedding_dim);
        !problem.empty()) {
      return failed("ONNX text embedding output is invalid for " + item_id + ": " + problem);
    }
    vectors.push_back(pool_text_embedding(output.data, attention_mask, embedding_dim));
    token_counts.push_back(segment.count);
  }

  TextEmbeddingOutcome outcome;
  outcome.vector = combine_text_embedding_segments(vectors, token_counts);
  if (!finite_and_nonzero(outcome.vector)) {
    return failed("Text embedding for " + item_id + " is not finite and nonzero");
  }
  return outcome;
}

TextEmbeddingOutcome embed_text_item(const svp::models::OnnxSession& session,
                                     const WordPieceTokenizer& tokenizer,
                                     const TextEmbeddingItem& item,
                                     std::uint32_t embedding_dim) {
  return embed_text(session, tokenizer, item.id, item.text, TextEmbeddingRole::search_document,
                    embedding_dim);
}

}  // namespace svp::vision
