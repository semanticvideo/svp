// Owned by Wave 2 area A (transcript chunks).
#include "embedding_categories/transcript_chunk_embedding_producer.hpp"

#include "engine/stage_task_environment.hpp"

#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_processor_ids.hpp"
#include "svp/package/transcript_chunk_embedding_references.hpp"
#include "svp/package/transcript_chunk_records.hpp"

#include <array>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace svp::builder {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;

constexpr std::array kCategories{EmbeddingCoverageCategory::transcript_chunk};
constexpr std::array kOwnerEntries{svp::package::kTranscriptChunksPath};

std::vector<std::string> required_sources(EmbeddingCoverageCategory category,
                                          const std::filesystem::path& staging_dir) {
  if (category != EmbeddingCoverageCategory::transcript_chunk) {
    throw std::logic_error("the transcript chunk unit does not cover this embedding category");
  }
  std::vector<std::string> sources;
  for (const svp::package::TranscriptChunk& chunk :
       svp::package::plan_staged_transcript_chunks(staging_dir).chunks) {
    sources.push_back(chunk.id);
  }
  return sources;
}

svp::vision::SearchDocumentEmbeddingRequest text_request(const EmbeddingJoinInputs& inputs) {
  svp::vision::SearchDocumentEmbeddingRequest request;
  request.model_cache_root = inputs.settings.model_cache_dir;
  request.threads = inputs.context.thread_plan.text_embedding;
  if (inputs.environment != nullptr && inputs.environment->vision_dispatch != nullptr) {
    request.dispatcher = inputs.environment->vision_dispatch->text_embeddings;
  }
  return request;
}

svp::vision::EmbeddingGenerationResult produce(const EmbeddingJoinInputs& inputs) {
  return embed_transcript_chunks(inputs.context.staging_dir, text_request(inputs));
}

// Its inputs are the transcript files the chunk policy read. A blocked
// transcript's words are not read.
EmbeddingUnitProcessor processor(const EmbeddingJoinInputs& inputs,
                                 const svp::vision::EmbeddingGenerationResult& /*produced*/) {
  EmbeddingUnitProcessor record{
      .id = std::string(svp::package::kTranscriptChunkEmbeddingProcessorId),
      .name = "SVP transcript chunk embedding",
      .version = "svp-transcript-chunk-embedding-v1",
      .input_refs = {std::string(svp::package::kTranscriptMetadataPath)},
      .runtime = "onnxruntime",
      .execution_provider = text_request(inputs).execution_provider,
      .parameters = {{"chunk_policy_id", svp::package::kTranscriptChunkPolicyId},
                     {"preprocessing_id", svp::vision::kTextEmbeddingPreprocessingId}}};
  if (svp::package::plan_staged_transcript_chunks(inputs.context.staging_dir).completed) {
    record.input_refs.emplace_back(svp::package::kTranscriptWordsPath);
  }
  return record;
}

}  // namespace

svp::vision::EmbeddingGenerationResult embed_transcript_chunks(
    const std::filesystem::path& staging_dir, svp::vision::SearchDocumentEmbeddingRequest request) {
  const std::string_view kind =
      svp::package::embedding_input_kind_name(EmbeddingInputKind::transcript_chunk);
  request.producer = std::string(kind);
  const svp::package::StagedTranscriptChunks staged =
      svp::package::plan_staged_transcript_chunks(staging_dir);

  std::vector<svp::vision::TextEmbeddingItem> items;
  items.reserve(staged.chunks.size());
  for (const svp::package::TranscriptChunk& chunk : staged.chunks) {
    items.push_back({.id = chunk.id,
                     .text = svp::package::render_transcript_chunk_text(staged.words, chunk)});
  }

  svp::vision::EmbeddingGenerationResult result;
  result.model_id = request.text_model_id;
  result.execution_provider = request.execution_provider;
  svp::vision::SearchDocumentEmbeddings embedded =
      svp::vision::embed_search_documents(request, items);
  if (!embedded.blocker.empty()) {
    result.blocker = "transcript chunk embeddings: " + embedded.blocker;
    return result;
  }
  for (std::size_t index = 0; index < staged.chunks.size(); ++index) {
    svp::vision::TextEmbeddingOutcome& outcome = embedded.outcomes[index];
    if (!outcome.error.empty()) {
      result.blocker = "transcript chunk embeddings: " + outcome.error;
      result.embeddings.clear();
      return result;
    }
    const svp::package::TranscriptChunk& chunk = staged.chunks[index];
    result.embeddings.push_back({.source_id = chunk.id,
                                 .set_id = std::string(svp::vision::kTextEmbeddingSetId),
                                 .input_kind = std::string(kind),
                                 .input_ref = chunk.id,
                                 .source_order = index,
                                 .start_us = chunk.start_us,
                                 .end_us = chunk.end_us,
                                 .vector = std::move(outcome.vector)});
  }
  if (embedded.model.has_value()) {
    result.embedding_model_available = true;
    result.embedding_generation_run = !result.embeddings.empty();
    result.model_id = embedded.model->model_id;
    result.model_bundle_id = embedded.model->model_bundle_id;
    if (!result.embeddings.empty()) {
      result.sets.push_back(svp::vision::text_embedding_set(*embedded.model, request.embedding_dim));
    }
  }
  return result;
}

EmbeddingCategoryProducer transcript_chunk_embedding_producer() {
  return {.categories = kCategories,
          .required_sources = required_sources,
          .produce = produce,
          .apply_references = svp::package::apply_transcript_chunk_embedding_references,
          .owner_entries = kOwnerEntries,
          .processor = processor};
}

}  // namespace svp::builder
