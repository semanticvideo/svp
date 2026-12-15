#include "speaker_voice/voice_package.hpp"

#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"
#include "speaker_voice/voice_source_timeline.hpp"
#include "svp/package/transcript_chunk_policy.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

constexpr std::string_view kTranscriptEntry = "transcript/transcript.json";
constexpr std::string_view kAudioAbsenceEntry = "media/audio/audio_absence.json";

// A voice processor record identifies the speaker selection policy (RC2
// §16.2.8, Provenance).
bool is_voice_processor(const nlohmann::json& record) {
  const auto* policy = object_field(record, "selection_policy");
  return policy != nullptr && json_string_field(*policy, "id") == kPolicy.id;
}

// original_audio_stream_ids and microphone_analysis_refs list the same streams
// in the same order when every stream was extracted for analysis. Lists of
// different lengths map nothing.
std::map<std::string, std::string> stream_audio_refs(const nlohmann::json& audio) {
  std::map<std::string, std::string> refs;
  if (!audio.is_object()) return refs;
  const auto streams = audio.find("original_audio_stream_ids");
  const auto analysis = audio.find("microphone_analysis_refs");
  if (streams == audio.end() || analysis == audio.end() || !streams->is_array() ||
      !analysis->is_array() || streams->size() != analysis->size()) {
    return refs;
  }
  for (std::size_t index = 0; index < streams->size(); ++index) {
    if (!(*streams)[index].is_string() || !(*analysis)[index].is_string()) return {};
    refs.emplace((*streams)[index].get<std::string>(), (*analysis)[index].get<std::string>());
  }
  return refs;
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
    transcript_completed_ = json_string_field(transcript.value, "asr_status") ==
                            svp::package::kTranscriptCompletedAsrStatus;
    if (const auto* diarization = object_field(transcript.value, "diarization")) {
      diarization_status_ = json_string_field(*diarization, "status").value_or("");
    }
  }
  const auto audio =
      read_json_from_package(layers.package_path(), std::string{kAudioAbsenceEntry});
  if (audio.has_value()) microphone_stream_audio_refs_ = stream_audio_refs(audio.value);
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

std::optional<selection::VoiceSampleTimeline> VoicePackage::confirmed_timeline(
    const nlohmann::json& processor, const std::string& source_audio_ref) {
  const auto [entry, added] = confirmed_timelines_.try_emplace({&processor, source_audio_ref});
  if (added) {
    const auto recorded = timeline(processor, source_audio_ref);
    if (recorded.has_value() && package_confirms_timeline(layers_, source_audio_ref, *recorded)) {
      entry->second = recorded;
    }
  }
  return entry->second;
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
