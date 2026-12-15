#pragma once

// Reading the staged transcript records voice embedding starts from. A
// malformed record throws SpeakerVoiceEmbeddingError.

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace svp::audio::speaker_voice {

// The records of a JSONL entry, in file order; none when the file is absent.
[[nodiscard]] std::vector<nlohmann::json> read_records(const std::filesystem::path& staging_dir,
                                                       std::string_view entry);

[[nodiscard]] std::string string_field(const nlohmann::json& record, const char* key,
                                       std::string_view entry);
[[nodiscard]] std::int64_t integer_field(const nlohmann::json& record, const char* key,
                                         std::string_view entry);

// transcript.json diarization.status.
[[nodiscard]] std::string diarization_status(const std::filesystem::path& staging_dir);

}  // namespace svp::audio::speaker_voice
