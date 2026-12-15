#include "embedding_coverage_enumerators.hpp"

#include "embedding_category_validations.hpp"
#include "json_record_fields.hpp"
#include "record_file_reader.hpp"

#include <string>
#include <utility>
#include <vector>

namespace svp::validation {
namespace {

constexpr std::string_view kTranscriptEntry = "transcript/transcript.json";
constexpr std::string_view kWordsEntry = "transcript/words.jsonl";

}  // namespace

EmbeddingCoverageEnumerator embedding_coverage_enumerator(
    svp::package::EmbeddingCoverageCategory category) {
  return embedding_category_validation(category).enumerator;
}

ExpectedEmbeddingSources unestablished_embedding_sources(std::string cause) {
  return ExpectedEmbeddingSources{.unestablished_cause = std::move(cause)};
}

const SourceLayer* required_source_layer(EmbeddingCoverageContext& context,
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

ExpectedEmbeddingSources every_source_record(EmbeddingCoverageContext& context,
                                             std::string_view entry,
                                             svp::package::EmbeddingInputKind kind) {
  std::optional<std::string> cause;
  const auto* layer = required_source_layer(context, entry, "id", cause);
  if (layer == nullptr) {
    return unestablished_embedding_sources(*cause);
  }
  ExpectedEmbeddingSources expected;
  for (const auto& record : layer->records) {
    if (const auto id = json_string_field(record.value, "id")) {
      expected.sources.push_back({kind, *id});
    }
  }
  return expected;
}

std::optional<std::vector<svp::package::TranscriptChunkWord>> completed_transcript_words(
    EmbeddingCoverageContext& context, std::optional<std::string>& cause) {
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
  const auto* words = required_source_layer(context, kWordsEntry, "id", cause);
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

}  // namespace svp::validation
