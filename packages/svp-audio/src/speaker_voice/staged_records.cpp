#include "speaker_voice/staged_records.hpp"

#include "svp/audio/speaker_voice_embedding.hpp"
#include "transcript_writer/internal.hpp"

#include <fstream>
#include <utility>

namespace svp::audio::speaker_voice {
namespace {

constexpr std::string_view kTranscriptEntry = "transcript/transcript.json";

}  // namespace

std::vector<nlohmann::json> read_records(const std::filesystem::path& staging_dir,
                                         std::string_view entry) {
  std::vector<nlohmann::json> records;
  std::ifstream input(staging_dir / entry);
  if (!input) {
    return records;
  }
  std::string line;
  while (std::getline(input, line)) {
    if (line.empty()) continue;
    nlohmann::json record = nlohmann::json::parse(line, nullptr, false);
    if (!record.is_object()) {
      throw SpeakerVoiceEmbeddingError(std::string(entry) + " holds a line that is not a record");
    }
    records.push_back(std::move(record));
  }
  return records;
}

std::string string_field(const nlohmann::json& record, const char* key, std::string_view entry) {
  const auto found = record.find(key);
  if (found == record.end() || !found->is_string()) {
    throw SpeakerVoiceEmbeddingError(std::string(entry) + " record has no string " + key);
  }
  return found->get<std::string>();
}

std::int64_t integer_field(const nlohmann::json& record, const char* key, std::string_view entry) {
  const auto found = record.find(key);
  if (found == record.end() || !found->is_number_integer()) {
    throw SpeakerVoiceEmbeddingError(std::string(entry) + " record has no integer " + key);
  }
  return found->get<std::int64_t>();
}

StagedTranscript read_staged_transcript(const std::filesystem::path& staging_dir) {
  std::ifstream input(staging_dir / kTranscriptEntry);
  const nlohmann::json transcript = nlohmann::json::parse(input, nullptr, false);
  if (!transcript.is_object() || !transcript.contains("diarization") ||
      !transcript["diarization"].is_object()) {
    throw SpeakerVoiceEmbeddingError(std::string(kTranscriptEntry) +
                                     " has no diarization object");
  }
  return {.completed = string_field(transcript, "asr_status", kTranscriptEntry) ==
                       transcript_writer_internal::asr_status_string(AsrStatus::ran),
          .diarization_status =
              string_field(transcript["diarization"], "status", kTranscriptEntry)};
}

}  // namespace svp::audio::speaker_voice
