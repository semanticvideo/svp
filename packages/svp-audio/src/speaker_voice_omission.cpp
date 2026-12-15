#include "speaker_voice/staged_records.hpp"
#include "svp/audio/speaker_voice_embedding.hpp"

#include <map>
#include <string>

namespace svp::audio {

void write_speaker_voice_omission(const std::filesystem::path& staging_dir) {
  std::map<std::string, SpeakerVoiceOutcome> outcomes;
  for (const nlohmann::json& speaker : speaker_voice::read_records(staging_dir, kSpeakersEntry)) {
    outcomes[speaker_voice::string_field(speaker, "id", kSpeakersEntry)].status =
        SpeakerVoiceOutcome::Status::omitted_by_request;
  }
  if (!outcomes.empty()) {
    write_speaker_voice_outcomes(staging_dir, outcomes);
  }
}

}  // namespace svp::audio
