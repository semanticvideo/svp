// Owned by Wave 2 area A (transcript chunks).
#include "transcript_chunk_embedding_validation.hpp"

#include "embedding_processor_records.hpp"
#include "json_schema_subset.hpp"
#include "svp/package/embedding_processor_ids.hpp"
#include "svp/package/transcript_chunk_policy.hpp"
#include "svp/package/transcript_chunk_records.hpp"

#include <set>
#include <string>
#include <vector>

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;

// Owning references are checked by reference validation, not compared here.
constexpr std::string_view kChunkEmbeddingRefField = "embedding_ref";

// Chunk records must be exactly the policy's windows (RC2 §16.2.5): the
// validator recomputes every field but the owning reference from the words.
void check_chunk_records(EmbeddingCoverageContext& context,
                         const SourceLayer& chunks,
                         const std::vector<svp::package::TranscriptChunk>& planned) {
  EmbeddingFindingAggregator findings;
  const auto chunks_path = entry_report_path(svp::package::kTranscriptChunksPath);
  std::set<std::string> planned_ids;
  for (const auto& chunk : planned) {
    planned_ids.insert(chunk.id);
    auto expected = svp::package::transcript_chunk_record(chunk);
    expected.erase(std::string{kChunkEmbeddingRefField});
    const auto* record = chunks.find(chunk.id);
    if (record == nullptr) {
      findings.add(kCodeEmbeddingRecordInvalid, chunks_path,
                   "a window of the transcript chunk policy has no chunk record", chunk.id);
      continue;
    }
    auto actual = record->value;
    if (actual.is_object()) {
      actual.erase(std::string{kChunkEmbeddingRefField});
    }
    if (actual != expected) {
      findings.add(kCodeEmbeddingRecordInvalid,
                   record_report_path(svp::package::kTranscriptChunksPath, record->line),
                   "chunk record differs from its transcript chunk policy window", chunk.id);
    }
  }
  for (const auto& record : chunks.records) {
    for (const auto& issue :
         validate_json_schema_subset(record.value, context.schemas.transcript_chunk_record)) {
      findings.add(kCodeEmbeddingRecordInvalid,
                   record_report_path(svp::package::kTranscriptChunksPath, record.line),
                   "chunk record violates transcript-chunk-record.schema.json at " + issue.path +
                       ": " + issue.message,
                   json_string_field(record.value, "id").value_or(""));
    }
    const auto id = json_string_field(record.value, "id");
    if (!id.has_value() || !planned_ids.contains(*id)) {
      findings.add(kCodeEmbeddingRecordInvalid,
                   record_report_path(svp::package::kTranscriptChunksPath, record.line),
                   "chunk record is not a window of the transcript chunk policy",
                   id.value_or(""));
    }
  }
  findings.flush(context.report, context.registry);
}

ExpectedEmbeddingSources transcript_chunk_sources(EmbeddingCoverageContext& context) {
  std::optional<std::string> cause;
  const auto words = completed_transcript_words(context, cause);
  if (!words.has_value()) {
    return unestablished_embedding_sources(*cause);
  }
  std::vector<svp::package::TranscriptChunk> planned;
  try {
    planned = svp::package::plan_transcript_chunks(svp::package::kTranscriptCompletedAsrStatus,
                                                   *words);
  } catch (const svp::package::TranscriptChunkPolicyError& error) {
    return unestablished_embedding_sources(std::string{"the word stream is malformed: "} +
                                           error.what());
  }
  const auto* chunks =
      required_source_layer(context, svp::package::kTranscriptChunksPath, "id", cause);
  if (chunks == nullptr) {
    return unestablished_embedding_sources(*cause);
  }
  check_chunk_records(context, *chunks, planned);

  ExpectedEmbeddingSources expected;
  for (const auto& chunk : planned) {
    expected.sources.push_back({EmbeddingInputKind::transcript_chunk, chunk.id});
  }
  return expected;
}

void check_row(const EmbeddingRowCheck& check) {
  if (!same_embedding_interval(check.row, check.source)) {
    check.reference.unresolved("row interval differs from its source record's interval");
  }
}

void check_processor(const EmbeddingCategoryCheck& check) {
  static constexpr EmbeddingInputKind kKinds[] = {EmbeddingInputKind::transcript_chunk};
  check_embedding_processor_record(check, svp::package::kTranscriptChunkEmbeddingProcessorId,
                                   kKinds);
}

}  // namespace

EmbeddingCategoryValidation transcript_chunk_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::transcript_chunk,
          .enumerator = transcript_chunk_sources,
          .check_row = check_row,
          .check_category = check_processor,
          .own_records_entry = svp::package::kTranscriptChunksPath};
}

}  // namespace svp::validation
