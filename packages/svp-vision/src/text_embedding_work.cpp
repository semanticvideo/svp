#include "svp/vision/text_embedding_work.hpp"

#include "svp/core/memory_diagnostics.hpp"
#include "svp/models/cache.hpp"
#include "svp/models/manifest.hpp"
#include "svp/models/verification.hpp"
#include "svp/vision/embedding_generation.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <stdexcept>

namespace svp::vision {
namespace {

// The manifest file of a model bundle, and the role of the file that
// computes each embedding (the nomic bundles name it "model").
constexpr std::string_view kModelManifestFileName = "model.svpmodel.json";
constexpr std::string_view kEmbeddingModelFileRole = "model";
constexpr std::string_view kTokenizerVocabFileRole = "tokenizer_vocab";

// The build's memory limit is checked around the first item, the last item
// and every this many items between them. The check reads process counters and
// writes a trace line when tracing is on, while one item's inference already
// checks the limit itself (svp/models/runtime.cpp), so the stage only samples.
constexpr std::size_t kItemsPerMemoryCheck = 25;

bool checks_memory(std::size_t index, std::size_t item_count) {
  return index == 0 || (index + 1) % kItemsPerMemoryCheck == 0 || index + 1 == item_count;
}

std::string model_file_digest(const svp::models::ModelBundleManifest& manifest) {
  for (const auto& file : manifest.files) {
    if (file.role == kEmbeddingModelFileRole) {
      return file.blake3.hex_value();
    }
  }
  return {};
}

TextEmbeddingModelLoad blocked(std::string blocker, bool bundle_found = true) {
  TextEmbeddingModelLoad load;
  load.bundle_found = bundle_found;
  load.blocker = std::move(blocker);
  return load;
}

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

std::size_t text_embedding_longest_input_tokens(const WordPieceTokenizer& tokenizer,
                                                std::string_view text, TextEmbeddingRole role) {
  const std::size_t tokens = tokenizer.encode(text_embedding_prefix(role)).size() +
                             tokenizer.encode(text).size() + kTextEmbeddingSpecialTokenCount;
  return std::min(tokens, kTextEmbeddingMaxSequenceTokens);
}

std::size_t text_embedding_input_token_bound(std::string_view text, TextEmbeddingRole role) {
  const std::size_t bytes =
      text_embedding_prefix(role).size() + text.size() + kTextEmbeddingSpecialTokenCount;
  return std::min(bytes, kTextEmbeddingMaxSequenceTokens);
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

TextEmbeddingModelLoad load_text_embedding_model(const std::filesystem::path& cache_root,
                                                 const std::string& model_id,
                                                 const std::string& execution_provider,
                                                 const svp::models::OrtThreadCounts& threads) {
  const auto bundle_dir = svp::models::find_model_bundle_dir(cache_root, model_id);
  if (!bundle_dir.has_value()) {
    return blocked("Embedding model bundle not found in cache: " + model_id, false);
  }
  std::optional<svp::models::ModelBundleManifest> manifest;
  try {
    manifest = svp::models::load_model_bundle_manifest(*bundle_dir / kModelManifestFileName);
  } catch (const std::exception& e) {
    return blocked(std::string("Failed to load model manifest: ") + e.what());
  }
  const auto verify_report = svp::models::verify_manifest_files(*manifest, *bundle_dir);
  if (!verify_report.ok()) {
    std::string verify_errors;
    for (const auto& issue : verify_report.issues) {
      if (issue.severity == svp::models::VerificationSeverity::error) {
        verify_errors += issue.message + "; ";
      }
    }
    return blocked("Manifest file BLAKE3 hash verification failed: " + verify_errors);
  }
  const std::string model_file_blake3 = model_file_digest(*manifest);
  if (model_file_blake3.empty()) {
    return blocked("Text model bundle manifest names no file with the model role");
  }
  std::filesystem::path vocab_path;
  for (const auto& file : manifest->files) {
    if (file.role == kTokenizerVocabFileRole) {
      vocab_path = *bundle_dir / file.path;
      break;
    }
  }
  if (vocab_path.empty()) {
    return blocked("Tokenizer vocabulary file not found in model bundle manifest");
  }
  TextEmbeddingModelLoad load;
  load.bundle_found = true;
  load.model.emplace();
  if (!load.model->tokenizer.load(vocab_path)) {
    return blocked("Failed to load tokenizer vocabulary: " + vocab_path.string());
  }
  try {
    svp::models::OnnxSessionOptions session_options;
    session_options.execution_provider = execution_provider;
    session_options.threads = threads;
    load.model->session = svp::models::OnnxSession::load(*manifest, *bundle_dir, session_options);
  } catch (const std::exception& e) {
    return blocked(std::string("Failed to load ONNX session: ") + e.what());
  }
  load.model->identity = TextEmbeddingModelIdentity{
      .model_id = manifest->model_id,
      .model_bundle_id = manifest->model_bundle_id,
      .model_blake3 = manifest->bundle_blake3.hex_value(),
      .model_file_blake3 = model_file_blake3};
  return load;
}

std::vector<TextEmbeddingOutcome> embed_search_documents(
    const LoadedTextEmbeddingModel& model, const SearchDocumentEmbeddingRequest& request,
    const std::vector<TextEmbeddingItem>& items) {
  if (request.producer.empty()) {
    throw std::invalid_argument("search document embeddings need a producer");
  }
  if (request.on_progress) {
    request.on_progress(0, items.size());
  }
  std::optional<std::vector<TextEmbeddingOutcome>> dispatched;
  if (request.dispatcher && !items.empty()) {
    std::vector<std::size_t> longest_input_tokens;
    longest_input_tokens.reserve(items.size());
    for (const TextEmbeddingItem& item : items) {
      longest_input_tokens.push_back(text_embedding_longest_input_tokens(
          model.tokenizer, item.text, TextEmbeddingRole::search_document));
    }
    dispatched = request.dispatcher(
        TextEmbeddingDispatch{.producer = request.producer,
                              .items = items,
                              .longest_input_tokens = longest_input_tokens},
        DispatchedModel{.model_id = model.identity.model_id,
                        .execution_provider = request.execution_provider,
                        .threads = request.threads},
        request.embedding_dim, request.on_progress);
    if (dispatched && dispatched->size() != items.size()) {
      throw DispatchedWorkError(request.producer + " text embeddings: " +
                                std::to_string(dispatched->size()) + " outcomes for " +
                                std::to_string(items.size()) + " items");
    }
  }
  std::vector<TextEmbeddingOutcome> outcomes;
  outcomes.reserve(items.size());
  for (std::size_t index = 0; index < items.size(); ++index) {
    const TextEmbeddingItem& item = items[index];
    const bool check_memory = checks_memory(index, items.size());
    if (check_memory) {
      svp::core::check_memory_limit("text_embedding.item.begin", {
          {"producer", request.producer},
          {"index", std::to_string(index)},
          {"total", std::to_string(items.size())},
          {"text_id", item.id},
          {"text_size", std::to_string(item.text.size())}
      });
    }
    if (dispatched && (*dispatched)[index].error.empty()) {
      outcomes.push_back(std::move((*dispatched)[index]));
      if (outcomes.back().vector.size() != request.embedding_dim) {
        throw DispatchedWorkError(request.producer + " text embeddings: vector for " + item.id +
                                  " has " + std::to_string(outcomes.back().vector.size()) +
                                  " values, not " + std::to_string(request.embedding_dim));
      }
    } else {
      // No dispatcher, or the dispatched item failed: embed it here, so a
      // failure is this Mac's (dispatched_work.hpp).
      std::unique_lock<std::mutex> turn;
      if (request.inference != nullptr) turn = std::unique_lock(*request.inference);
      outcomes.push_back(
          embed_text_item(model.session, model.tokenizer, item, request.embedding_dim));
      if (!outcomes.back().error.empty()) {
        return outcomes;
      }
    }
    // Dispatched progress was reported as the outcomes arrived.
    if (request.on_progress && !dispatched) {
      request.on_progress(index + 1, items.size());
    }
    if (check_memory) {
      svp::core::check_memory_limit("text_embedding.item.complete", {
          {"producer", request.producer},
          {"index", std::to_string(index)},
          {"total", std::to_string(items.size())},
          {"entries", std::to_string(outcomes.size())}
      });
    }
  }
  return outcomes;
}

TextEmbeddingModelLoad load_text_embedding_model(const SearchDocumentEmbeddingRequest& request) {
  return load_text_embedding_model(request.model_cache_root.empty()
                                       ? svp::models::model_cache_root()
                                       : request.model_cache_root,
                                   request.text_model_id, request.execution_provider,
                                   request.threads);
}

SearchDocumentEmbeddings embed_search_documents(const SearchDocumentEmbeddingRequest& request,
                                                const std::vector<TextEmbeddingItem>& items) {
  if (request.producer.empty()) {
    throw std::invalid_argument("search document embeddings need a producer");
  }
  SearchDocumentEmbeddings result;
  if (items.empty()) {
    return result;
  }
  if (!svp::models::OnnxSession::is_available()) {
    result.blocker = "ONNX Runtime is not available in this build";
    return result;
  }
  std::optional<TextEmbeddingModelLoad> own;
  if (!request.shared_model) {
    own = load_text_embedding_model(request);
  }
  const TextEmbeddingModelLoad& load = own ? *own : request.shared_model();
  if (!load.model.has_value()) {
    result.blocker = load.blocker;
    return result;
  }
  result.outcomes = embed_search_documents(*load.model, request, items);
  result.model = load.model->identity;
  return result;
}

ProducedEmbeddingSet text_embedding_set(const TextEmbeddingModelIdentity& model,
                                        std::uint32_t dimension) {
  return ProducedEmbeddingSet{.id = std::string(kTextEmbeddingSetId),
                              .modality = std::string(kTextEmbeddingModality),
                              .model_id = model.model_id,
                              .model_bundle_id = model.model_bundle_id,
                              .model_blake3 = model.model_blake3,
                              .model_file_blake3 = model.model_file_blake3,
                              .preprocessing_id = std::string(kTextEmbeddingPreprocessingId),
                              .source_slug = std::string(kTextEmbeddingSourceSlug),
                              .dimension = dimension};
}

}  // namespace svp::vision
