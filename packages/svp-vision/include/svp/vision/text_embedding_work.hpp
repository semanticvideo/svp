#pragma once

// The text embedding transform of the reference contract
// `nomic_text_v1_5_search_v1` (RC2 §5.10 "Text contract",
// spec/registries/reference-model-set.json): task prefix, tokenization
// (text_tokenizer.hpp), one model input per segment of at most the usable
// sequence length, attention-mask mean pooling, layer normalization without
// affine parameters, L2 normalization, and the token-weighted combination of
// overflow segments. generate_embeddings and the embed.text_batch task both
// run embed_text_item, so a vector a worker computes is the vector the stage
// itself would have produced. The package's embedding block writer checks
// every vector it stores (svp/package/embedding_vector_validity.hpp).

#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/models/runtime.hpp"
#include "svp/vision/dispatched_work.hpp"
#include "svp/vision/text_tokenizer.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace svp::vision {

// The contract's identity, recorded as the text set's preprocessing_id.
inline constexpr std::string_view kTextEmbeddingPreprocessingId = "nomic_text_v1_5_search_v1";
// Task prefixes: stored text is a search document; a search query uses the
// query prefix (the contract's document_prefix and query_prefix).
inline constexpr std::string_view kSearchDocumentPrefix = "search_document: ";
inline constexpr std::string_view kSearchQueryPrefix = "search_query: ";
// Usable sequence length of the pinned graph, [CLS] and [SEP] included
// (max_sequence_tokens), verified against the upstream model on the parity
// fixture. The model was trained on 2,048 positions; the contract still uses
// the verified 8,192.
inline constexpr std::size_t kTextEmbeddingMaxSequenceTokens = 8192;
// [CLS] and [SEP] around every model input (special_token_count).
inline constexpr std::size_t kTextEmbeddingSpecialTokenCount = 2;
// The recipe's epsilons (postprocessing mean_pool_mask_floor,
// layer_norm_eps, l2_eps): the upstream pooling helper and torch defaults.
inline constexpr double kTextEmbeddingMeanPoolMaskFloor = 1e-9;
inline constexpr double kTextEmbeddingLayerNormEpsilon = 1e-5;
inline constexpr double kTextEmbeddingL2Epsilon = 1e-12;

// RC2 §16.2 input kind of a text observation's embedding.
inline constexpr std::string_view kTextObservationInputKind = "text_observation";

// The package text set every text producer fills (RC2 §16.1): one set per
// model artifact and contract, so text observations, transcript chunks and
// scene windows share it.
inline constexpr std::string_view kTextEmbeddingSetId = "embedset_text_nomic_v15";
inline constexpr std::string_view kTextEmbeddingModality = "text";
inline constexpr std::string_view kTextEmbeddingSourceSlug = "nomic-ai/nomic-embed-text-v1.5";
// The pinned text model's output dimension (RC2 §5.10, reference model set).
inline constexpr std::uint32_t kTextEmbeddingDimension = 768;

enum class TextEmbeddingRole {
  search_document,
  search_query,
};

[[nodiscard]] std::string_view text_embedding_prefix(TextEmbeddingRole role);

// Content tokens [first, first + count) of one model input.
struct TextEmbeddingSegment {
  std::size_t first = 0;
  std::size_t count = 0;

  bool operator==(const TextEmbeddingSegment&) const = default;
};

// Contiguous, non-overlapping segments, in token order, that cover
// `content_tokens` tokens with at most `capacity` each and every segment but
// the last full. No content is one empty segment: the prefix alone is still
// embedded. Throws std::invalid_argument when `capacity` is 0.
[[nodiscard]] std::vector<TextEmbeddingSegment> plan_text_embedding_segments(
    std::size_t content_tokens, std::size_t capacity);

// One model input's vector: mean of `last_hidden_state` rows
// (sequence x embedding_dim, row-major) over the attention mask, layer
// normalization over the whole vector without affine parameters, then L2
// normalization.
[[nodiscard]] std::vector<float> pool_text_embedding(std::span<const float> last_hidden_state,
                                                     std::span<const std::int64_t> attention_mask,
                                                     std::uint32_t embedding_dim);

// The segments' vectors summed in token order, each weighted by its content
// token count, then L2-normalized. A single segment's vector is returned
// unchanged. Throws std::invalid_argument when the counts do not match the
// vectors or the vectors differ in size.
[[nodiscard]] std::vector<float> combine_text_embedding_segments(
    const std::vector<std::vector<float>>& vectors, std::span<const std::size_t> token_counts);

struct TextEmbeddingItem {
  // The observation id, named in a failure's blocker text.
  std::string id;
  std::string text;

  bool operator==(const TextEmbeddingItem&) const = default;
};

struct TextEmbeddingOutcome {
  // embedding_dim floats when `error` is empty.
  std::vector<float> vector;
  // The stage's blocker text for this observation when it failed.
  std::string error;

  bool operator==(const TextEmbeddingOutcome&) const = default;
};

// `text` under `role`, as the contract embeds it. A failed inference, an
// output of the wrong shape, or a vector that is not finite and nonzero is
// an error naming `id` (RC2 §5.10 text contract item 6).
[[nodiscard]] TextEmbeddingOutcome embed_text(const svp::models::OnnxSession& session,
                                              const WordPieceTokenizer& tokenizer,
                                              std::string_view id, std::string_view text,
                                              TextEmbeddingRole role,
                                              std::uint32_t embedding_dim);

// One stored text, as the stage embeds it: a search document.
[[nodiscard]] TextEmbeddingOutcome embed_text_item(const svp::models::OnnxSession& session,
                                                   const WordPieceTokenizer& tokenizer,
                                                   const TextEmbeddingItem& item,
                                                   std::uint32_t embedding_dim);

// The length in tokens, [CLS] and [SEP] included, of the longest model input
// embed_text runs for `text` under `role`: its whole input, or a full
// segment when the input overflows kTextEmbeddingMaxSequenceTokens. Inference
// memory follows it (svp/vision/tasks/embed_text_batch_spec.hpp).
[[nodiscard]] std::size_t text_embedding_longest_input_tokens(const WordPieceTokenizer& tokenizer,
                                                              std::string_view text,
                                                              TextEmbeddingRole role);

// An upper bound of text_embedding_longest_input_tokens without a tokenizer:
// the UTF-8 bytes of the prefix and the text plus the special tokens, at most
// kTextEmbeddingMaxSequenceTokens. Every WordPiece token, [UNK] included,
// stands for at least one byte of its word.
[[nodiscard]] std::size_t text_embedding_input_token_bound(std::string_view text,
                                                           TextEmbeddingRole role);

// One dispatch of a producer's stored texts.
struct TextEmbeddingDispatch {
  // The RC2 §16.2 input kind whose items these are, for example
  // "text_observation" or "transcript_chunk": dispatched task IDs carry it,
  // so the dispatches of different producers never share an ID.
  std::string_view producer;
  const std::vector<TextEmbeddingItem>& items;
  // Per item, text_embedding_longest_input_tokens under search_document: the
  // tasks' memory estimates scale with it.
  const std::vector<std::size_t>& longest_input_tokens;
};

// Embeds every item of `dispatch` with `model` into `embedding_dim` values
// and returns one outcome per item, in item order; nullopt when the items must
// be embedded in the stage itself. `on_progress(done, total)` is called as
// outcomes arrive. Throws DispatchedWorkError when it cannot deliver.
using TextEmbeddingDispatcher =
    std::function<std::optional<std::vector<TextEmbeddingOutcome>>(
        const TextEmbeddingDispatch& dispatch, const DispatchedModel& model,
        std::uint32_t embedding_dim,
        const std::function<void(std::size_t done, std::size_t total)>& on_progress)>;

// The verified text model bundle a set records (RC2 §16.1 set rule 2).
struct TextEmbeddingModelIdentity {
  std::string model_id;
  std::string model_bundle_id;
  // The bundle digest.
  std::string model_blake3;
  // The digest of the bundle file with the embedding model role.
  std::string model_file_blake3;

  bool operator==(const TextEmbeddingModelIdentity&) const = default;
};

// The text model, verified against its bundle manifest and loaded with its
// tokenizer vocabulary.
struct LoadedTextEmbeddingModel {
  TextEmbeddingModelIdentity identity;
  WordPieceTokenizer tokenizer;
  svp::models::OnnxSession session;
};

struct TextEmbeddingModelLoad {
  // The model's bundle was found in the cache.
  bool bundle_found = false;
  // Set when `blocker` is empty.
  std::optional<LoadedTextEmbeddingModel> model;
  // Why the model could not be found, verified or loaded.
  std::string blocker;
};

// Finds `model_id`'s bundle in `cache_root`, verifies every file's BLAKE3
// against its manifest, and loads its vocabulary and ONNX session.
[[nodiscard]] TextEmbeddingModelLoad load_text_embedding_model(
    const std::filesystem::path& cache_root, const std::string& model_id,
    const std::string& execution_provider, const svp::models::OrtThreadCounts& threads);

// A text producer's stored texts, embedded as search documents
// (embed_search_documents).
struct SearchDocumentEmbeddingRequest {
  std::filesystem::path model_cache_root;
  std::string text_model_id = svp::models::kNomicEmbedTextV15ModelId;
  std::string execution_provider = "cpu";
  // ThreadPlan text_embedding role.
  svp::models::OrtThreadCounts threads;
  std::uint32_t embedding_dim = kTextEmbeddingDimension;
  // The producer's RC2 §16.2 input kind (TextEmbeddingDispatcher); required.
  std::string producer;
  // Empty: every item is embedded here.
  TextEmbeddingDispatcher dispatcher;
  // The model already loaded, or why it could not be, for a caller that
  // shares one load between producers (called only when there are items).
  // Empty: the request loads its own.
  std::function<const TextEmbeddingModelLoad&()> shared_model;
  // Held while each item is embedded here, for a caller that runs other
  // models at the same time; never during a dispatch. Null: nothing is held.
  std::mutex* inference = nullptr;
  std::function<void(std::size_t done, std::size_t total)> on_progress;
};

// The model `request` names, loaded as embed_search_documents loads it.
[[nodiscard]] TextEmbeddingModelLoad load_text_embedding_model(
    const SearchDocumentEmbeddingRequest& request);

struct SearchDocumentEmbeddings {
  // The model that embedded the items; nullopt for no items or a blocker.
  std::optional<TextEmbeddingModelIdentity> model;
  // One outcome per item, in item order, when `blocker` is empty. An item
  // whose embedding failed is the last one: the items after it are not run.
  std::vector<TextEmbeddingOutcome> outcomes;
  // Why the model could not be used (runtime, bundle, vocabulary, session).
  std::string blocker;
};

// Embeds `items` under the search_document role: the one path every text
// producer uses. Dispatched outcomes are used when the dispatcher delivers
// them; an item it failed is embedded here, so a failure is this Mac's
// (dispatched_work.hpp). The build's memory limit is checked as items
// complete. Throws std::invalid_argument for an empty producer,
// DispatchedWorkError when the dispatcher cannot deliver or returns a wrong
// count or size, and what svp::core::check_memory_limit throws.
// No items load nothing.
[[nodiscard]] SearchDocumentEmbeddings embed_search_documents(
    const SearchDocumentEmbeddingRequest& request, const std::vector<TextEmbeddingItem>& items);

// The same with a model the caller loaded; `request`'s cache root and model ID
// are not used. Returns SearchDocumentEmbeddings::outcomes.
[[nodiscard]] std::vector<TextEmbeddingOutcome> embed_search_documents(
    const LoadedTextEmbeddingModel& model, const SearchDocumentEmbeddingRequest& request,
    const std::vector<TextEmbeddingItem>& items);

struct ProducedEmbeddingSet;

// The package text set (kTextEmbeddingSetId) of `model`'s vectors under this
// contract (embedding_generation.hpp defines ProducedEmbeddingSet).
[[nodiscard]] ProducedEmbeddingSet text_embedding_set(const TextEmbeddingModelIdentity& model,
                                                      std::uint32_t dimension);

}  // namespace svp::vision
