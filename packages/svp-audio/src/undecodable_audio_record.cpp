#include "undecodable_audio_record.hpp"

#include <nlohmann/json.hpp>

namespace svp::audio {

nlohmann::json undecodable_audio_streams_to_json(
    const std::vector<svp::media::AudioStreamProbe>& streams) {
  nlohmann::json records = nlohmann::json::array();
  for (const svp::media::AudioStreamProbe& stream : streams) {
    nlohmann::json record = {
        {"source_audio_stream_id", stream.id},
        {"source_stream_index", stream.index},
    };
    if (!stream.codec_name.empty()) {
      record["codec_name"] = stream.codec_name;
    }
    if (stream.channels > 0) {
      record["channels"] = stream.channels;
    }
    if (stream.sample_rate > 0) {
      record["sample_rate"] = stream.sample_rate;
    }
    records.push_back(std::move(record));
  }
  return records;
}

}  // namespace svp::audio
