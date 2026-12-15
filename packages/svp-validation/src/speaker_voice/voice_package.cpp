#include "speaker_voice/voice_package.hpp"

#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

constexpr std::string_view kTranscriptEntry = "transcript/transcript.json";

// A voice processor record identifies the speaker selection policy (RC2
// §16.2.8, Provenance).
bool is_voice_processor(const nlohmann::json& record) {
  const auto* policy = object_field(record, "selection_policy");
  return policy != nullptr && json_string_field(*policy, "id") == kPolicy.id;
}

nlohmann::json load_schema(const std::filesystem::path& path) {
  std::ifstream input(path);
  nlohmann::json schema = nlohmann::json::parse(input, nullptr, false);
  if (!input || schema.is_discarded() || !schema.is_object()) {
    throw std::runtime_error("cannot read " + path.filename().string());
  }
  return schema;
}

}  // namespace

const nlohmann::json* object_field(const nlohmann::json& record, std::string_view key) {
  if (!record.is_object()) return nullptr;
  const auto found = record.find(std::string{key});
  return found != record.end() && found->is_object() ? &*found : nullptr;
}

std::optional<std::vector<selection::SampleRange>> sample_ranges(const nlohmann::json& value) {
  if (!value.is_array()) return std::nullopt;
  std::vector<selection::SampleRange> ranges;
  for (const auto& pair : value) {
    if (!pair.is_array() || pair.size() != 2 || !pair[0].is_number_integer() ||
        !pair[1].is_number_integer()) {
      return std::nullopt;
    }
    ranges.push_back({.start = pair[0].get<std::int64_t>(), .end = pair[1].get<std::int64_t>()});
  }
  return ranges;
}

VoicePackage::VoicePackage(EmbeddingSourceLayers& layers)
    : layers_(layers),
      speakers_(layers.layer(kSpeakersEntry, "id")),
      observations_(layers.layer(kVoiceObservationsEntry, "id")),
      processors_(layers.layer(kProcessorsEntry, "id")) {
  const auto transcript =
      read_json_from_package(layers.package_path(), std::string{kTranscriptEntry});
  if (transcript.has_value()) {
    if (const auto* diarization = object_field(transcript.value, "diarization")) {
      diarization_status_ = json_string_field(*diarization, "status").value_or("");
    }
  }
  for (const auto& record : processors_.records) {
    if (is_voice_processor(record.value)) {
      voice_processors_.push_back(&record);
    }
  }
}

std::optional<selection::VoiceEvidenceKind> VoicePackage::evidence_kind() const {
  return selection::voice_evidence_kind_of(diarization_status_);
}

const SourceLayer& VoicePackage::evidence_layer(selection::VoiceEvidenceKind kind) const {
  return layers_.layer(selection::voice_evidence_entry(kind), "id");
}

const nlohmann::json* VoicePackage::voice_processor(const nlohmann::json& owner) const {
  const auto id = json_string_field(owner, "processor_id");
  if (!id.has_value()) return nullptr;
  const auto* record = processors_.find(*id);
  return record != nullptr && is_voice_processor(record->value) ? &record->value : nullptr;
}

std::optional<selection::VoiceSampleTimeline> VoicePackage::timeline(
    const nlohmann::json& processor, std::string_view source_audio_ref) {
  const auto found = processor.find("sources");
  if (found == processor.end() || !found->is_array()) return std::nullopt;
  for (const auto& source : *found) {
    if (json_string_field(source, "source_audio_ref") != source_audio_ref) continue;
    const auto rate = json_integer_field(source, "sample_rate_hz");
    const auto origin = json_integer_field(source, "media_time_origin_us");
    const auto analyzed = json_integer_field(source, "analyzed_sample_count");
    if (!rate || !origin || !analyzed || *analyzed < 0) return std::nullopt;
    return selection::VoiceSampleTimeline{
        .sample_rate_hz = *rate, .media_time_origin_us = *origin, .analyzed_sample_count = *analyzed};
  }
  return std::nullopt;
}

void check_schema(const VoiceCheck& check, const SourceLayer& layer, std::string_view entry,
                  std::string_view schema_file) {
  const auto schema = load_schema(check.category.schemas.schema_root / schema_file);
  for (const auto& record : layer.records) {
    for (const auto& issue : validate_json_schema_subset(record.value, schema)) {
      check.findings.add(kCodeEmbeddingRecordInvalid, record_report_path(entry, record.line),
                         "record violates " + std::string{schema_file} + " at " + issue.path +
                             ": " + issue.message,
                         json_string_field(record.value, "id").value_or(""));
    }
  }
}

}  // namespace svp::validation::speaker_voice
