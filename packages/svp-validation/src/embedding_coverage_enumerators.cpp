#include "embedding_coverage_enumerators.hpp"

#include "embedding_finding_aggregator.hpp"
#include "json_record_fields.hpp"
#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"
#include "svp/package/transcript_chunk_policy.hpp"
#include "svp/package/transcript_chunk_records.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;

constexpr std::string_view kTranscriptEntry = "transcript/transcript.json";
constexpr std::string_view kWordsEntry = "transcript/words.jsonl";
constexpr std::string_view kTextObservationsEntry = "text/text_observations.jsonl";
constexpr std::string_view kShotsEntry = "timeline/shots.jsonl";
constexpr std::string_view kScenesEntry = "timeline/scenes.jsonl";
// Owning references are checked by reference validation, not compared here.
constexpr std::string_view kChunkEmbeddingRefField = "embedding_ref";

ExpectedEmbeddingSources unestablished(std::string cause) {
  return ExpectedEmbeddingSources{.unestablished_cause = std::move(cause)};
}

// The layer's records, or the cause that keeps the category from being
// established.
const SourceLayer* required_layer(EmbeddingCoverageContext& context,
                                  std::string_view entry,
                                  std::string_view id_field,
                                  std::optional<std::string>& cause) {
  const auto& layer = context.layers.layer(entry, id_field);
  if (!layer.readable()) {
    cause = std::string{entry} + (layer.present ? " is not readable" : " is absent");
    return nullptr;
  }
  return &layer;
}

// The finalized word stream of a completed transcript, or the cause that
// keeps transcript-derived categories from being established: a transcript
// whose asr_status is not `ran` is a processing failure, never an empty
// category (RC2 §16.2.3 rule 3).
std::optional<std::vector<svp::package::TranscriptChunkWord>> completed_words(
    EmbeddingCoverageContext& context,
    std::optional<std::string>& cause) {
  const auto transcript =
      read_json_from_package(context.layers.package_path(), std::string{kTranscriptEntry});
  if (!transcript.has_value()) {
    cause = std::string{kTranscriptEntry} + " is not readable";
    return std::nullopt;
  }
  const auto status = json_string_field(transcript.value, "asr_status");
  if (status != svp::package::kTranscriptCompletedAsrStatus) {
    cause = "the transcript is blocked: asr_status is not " +
            std::string{svp::package::kTranscriptCompletedAsrStatus};
    return std::nullopt;
  }
  const auto* words = required_layer(context, kWordsEntry, "id", cause);
  if (words == nullptr) {
    return std::nullopt;
  }
  std::vector<nlohmann::json> values;
  values.reserve(words->records.size());
  for (const auto& record : words->records) {
    values.push_back(record.value);
  }
  try {
    return svp::package::transcript_chunk_words_from_records(values);
  } catch (const svp::package::TranscriptChunkPolicyError& error) {
    cause = std::string{"the word stream is malformed: "} + error.what();
    return std::nullopt;
  }
}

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
  const auto words = completed_words(context, cause);
  if (!words.has_value()) {
    return unestablished(*cause);
  }
  std::vector<svp::package::TranscriptChunk> planned;
  try {
    planned = svp::package::plan_transcript_chunks(svp::package::kTranscriptCompletedAsrStatus,
                                                   *words);
  } catch (const svp::package::TranscriptChunkPolicyError& error) {
    return unestablished(std::string{"the word stream is malformed: "} + error.what());
  }
  const auto* chunks = required_layer(context, svp::package::kTranscriptChunksPath, "id", cause);
  if (chunks == nullptr) {
    return unestablished(*cause);
  }
  check_chunk_records(context, *chunks, planned);

  ExpectedEmbeddingSources expected;
  for (const auto& chunk : planned) {
    expected.sources.push_back({EmbeddingInputKind::transcript_chunk, chunk.id});
  }
  return expected;
}

// One text embedding per visible-text observation with text: its
// normalized_text, or raw_text when normalized_text is empty, is nonempty
// (RC2 §16.2.3). Its row keeps the region reference.
ExpectedEmbeddingSources visible_text_sources(EmbeddingCoverageContext& context) {
  std::optional<std::string> cause;
  const auto* observations =
      required_layer(context, kTextObservationsEntry, "text_observation_id", cause);
  if (observations == nullptr) {
    return unestablished(*cause);
  }
  ExpectedEmbeddingSources expected;
  std::set<std::string> regions;
  for (const auto& record : observations->records) {
    const auto normalized = json_string_field(record.value, "normalized_text").value_or("");
    const auto text =
        normalized.empty() ? json_string_field(record.value, "raw_text").value_or("") : normalized;
    const auto region = json_string_field(record.value, "text_region_id");
    if (!text.empty() && region.has_value() && regions.insert(*region).second) {
      expected.sources.push_back({EmbeddingInputKind::text_observation, *region});
    }
  }
  return expected;
}

ExpectedEmbeddingSources every_record(EmbeddingCoverageContext& context,
                                      std::string_view entry,
                                      EmbeddingInputKind kind) {
  std::optional<std::string> cause;
  const auto* layer = required_layer(context, entry, "id", cause);
  if (layer == nullptr) {
    return unestablished(*cause);
  }
  ExpectedEmbeddingSources expected;
  for (const auto& record : layer->records) {
    if (const auto id = json_string_field(record.value, "id")) {
      expected.sources.push_back({kind, *id});
    }
  }
  return expected;
}

ExpectedEmbeddingSources shot_keyframe_sources(EmbeddingCoverageContext& context) {
  return every_record(context, kShotsEntry, EmbeddingInputKind::shot_keyframe);
}

ExpectedEmbeddingSources scene_visual_sources(EmbeddingCoverageContext& context) {
  return every_record(context, kScenesEntry, EmbeddingInputKind::scene_visual);
}

// One text embedding per scene whose transcript window has words with
// observed text (RC2 §16.2.6 item 1): unattached words starting in the
// half-open scene interval, plus the records attached to them.
ExpectedEmbeddingSources scene_text_sources(EmbeddingCoverageContext& context) {
  std::optional<std::string> cause;
  const auto words = completed_words(context, cause);
  if (!words.has_value()) {
    return unestablished(*cause);
  }
  const auto* scenes = required_layer(context, kScenesEntry, "id", cause);
  if (scenes == nullptr) {
    return unestablished(*cause);
  }

  // Each unit's start and whether any of its records has observed text.
  std::map<std::string, std::pair<std::int64_t, bool>> units;
  for (const auto& word : *words) {
    if (!word.attached_to_word_id.has_value()) {
      units[word.id] = {word.start_us, !word.text.empty()};
    }
  }
  for (const auto& word : *words) {
    if (word.attached_to_word_id.has_value() && !word.text.empty()) {
      if (const auto owner = units.find(*word.attached_to_word_id); owner != units.end()) {
        owner->second.second = true;
      }
    }
  }

  std::vector<std::int64_t> text_unit_starts;
  for (const auto& [unit, facts] : units) {
    if (facts.second) {
      text_unit_starts.push_back(facts.first);
    }
  }
  std::sort(text_unit_starts.begin(), text_unit_starts.end());

  ExpectedEmbeddingSources expected;
  for (const auto& record : scenes->records) {
    const auto id = json_string_field(record.value, "id");
    const auto start = json_integer_field(record.value, "start_us");
    const auto end = json_integer_field(record.value, "end_us");
    if (!id.has_value() || !start.has_value() || !end.has_value()) {
      continue;
    }
    const auto first =
        std::lower_bound(text_unit_starts.begin(), text_unit_starts.end(), *start);
    if (first != text_unit_starts.end() && *first < *end) {
      expected.sources.push_back({EmbeddingInputKind::scene_transcript_window, *id});
    }
  }
  return expected;
}

}  // namespace

EmbeddingCoverageEnumerator embedding_coverage_enumerator(EmbeddingCoverageCategory category) {
  switch (category) {
    case EmbeddingCoverageCategory::transcript_chunk: return transcript_chunk_sources;
    case EmbeddingCoverageCategory::visible_text: return visible_text_sources;
    case EmbeddingCoverageCategory::shot_keyframe: return shot_keyframe_sources;
    case EmbeddingCoverageCategory::scene_text: return scene_text_sources;
    case EmbeddingCoverageCategory::scene_visual: return scene_visual_sources;
    case EmbeddingCoverageCategory::entity_primary_crop:
    case EmbeddingCoverageCategory::speaker_voice: return nullptr;
  }
  return nullptr;
}

}  // namespace svp::validation
