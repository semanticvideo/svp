// Owned by Wave 2 area E (#223 speaker voice): transcript/speaker_voice_observations.jsonl
// records (RC2 §16.2.8, voice observation records).
#include "svp/audio/speaker_voice_embedding.hpp"

#include "svp/audio/voice_selection/voice_selection_policy.hpp"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <system_error>

namespace svp::audio {
namespace {

using SourceUnit = DiarizationVoiceObservation::SourceUnit;

// RC2 §16.2.8 rule 1: the window index and chunk ordinal take at least six
// digits, the observation ordinal at least four.
constexpr int kIndexDigits = 6;
constexpr int kOrdinalDigits = 4;

}  // namespace

std::string speaker_voice_observation_id(const SpeakerVoiceObservationRecord& record) {
  std::ostringstream id;
  id << std::setfill('0') << "voiceobs_";
  if (record.source_unit == SourceUnit::fallback_chunk) {
    id << 'c' << std::setw(kIndexDigits) << record.chunk_ordinal;
  } else {
    id << 'w' << std::setw(kIndexDigits) << record.window_index << '_'
       << std::setw(kOrdinalDigits) << record.observation_ordinal;
  }
  return id.str();
}

nlohmann::json speaker_voice_observation_json(const SpeakerVoiceObservationRecord& record) {
  nlohmann::json ranges = nlohmann::json::array();
  for (const DiarizationSampleRange& range : record.sampled_ranges) {
    ranges.push_back({range.start, range.end});
  }
  nlohmann::json value = {
      {"id", speaker_voice_observation_id(record)},
      {"speaker_ids", record.speaker_ids},
      {"status", record.embedded ? "embedded" : "below_minimum"},
      {"source_audio_ref", record.source_audio_ref},
      {"sampled_sample_ranges", std::move(ranges)},
      {"sampled_sample_count", record.sampled_sample_count},
      {"selection_policy_id", voice_selection::kDiarizationObservationSamplesV1},
      {"processor_id", kVoiceEmbeddingProcessorId},
  };
  if (record.source_unit == SourceUnit::fallback_chunk) {
    value["source_unit"] = "fallback_chunk_observation";
    value["chunk_ordinal"] = record.chunk_ordinal;
  } else {
    value["source_unit"] = "diarization_window_observation";
    value["window_index"] = record.window_index;
    value["observation_ordinal"] = record.observation_ordinal;
  }
  if (record.has_interval) {
    value["start_us"] = record.start_us;
    value["end_us"] = record.end_us;
  }
  return value;
}

void write_speaker_voice_observation_records(
    const std::filesystem::path& staging_dir,
    std::vector<SpeakerVoiceObservationRecord> records) {
  std::stable_sort(records.begin(), records.end(),
                   [](const SpeakerVoiceObservationRecord& left,
                      const SpeakerVoiceObservationRecord& right) {
                     return speaker_voice_observation_id(left) <
                            speaker_voice_observation_id(right);
                   });
  const std::filesystem::path path = staging_dir / kSpeakerVoiceObservationsEntry;
  const std::filesystem::path temporary = path.string() + ".tmp";
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    for (const SpeakerVoiceObservationRecord& record : records) {
      output << speaker_voice_observation_json(record).dump() << '\n';
    }
    if (!output) {
      throw SpeakerVoiceEmbeddingError("cannot write " +
                                       std::string(kSpeakerVoiceObservationsEntry));
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error) {
    std::filesystem::remove(temporary, error);
    throw SpeakerVoiceEmbeddingError("cannot replace " +
                                     std::string(kSpeakerVoiceObservationsEntry));
  }
}

}  // namespace svp::audio
