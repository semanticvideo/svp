#include "svp/media/audio_decoder_availability.hpp"

#include <cassert>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

// The shape `ffmpeg -codecs` prints, with made-up codecs.
constexpr const char* kCodecList =
    "Codecs:\n"
    " D..... = Decoding supported\n"
    " .E.... = Encoding supported\n"
    " ..A... = Audio codec\n"
    " -------\n"
    " D.V.L. videocodec           A video codec\n"
    " DEA.L. bothways             Decoded and encoded (decoders: one two) (encoders: one)\n"
    " D.AI.S decodeonly           Decoded only\n"
    " .EA.L. encodeonly           Encoded only (encoders: D)\n"
    " ..A.L. neither              Known by name only\n";

svp::media::AudioStreamProbe stream(std::int32_t index, const std::string& codec) {
  svp::media::AudioStreamProbe probe;
  probe.id = "astream_000" + std::to_string(index);
  probe.index = index;
  probe.codec_name = codec;
  return probe;
}

svp::media::MediaProbe probe_of(std::initializer_list<const char*> codecs) {
  svp::media::MediaProbe probe;
  std::int32_t index = 1;
  for (const char* codec : codecs) {
    probe.audio_streams.push_back(stream(index++, codec));
  }
  return probe;
}

std::string failure(const std::function<void()>& run) {
  try {
    run();
  } catch (const std::runtime_error& error) {
    return error.what();
  }
  return {};
}

bool says(const std::string& message, const std::string& part) {
  return message.find(part) != std::string::npos;
}

void test_each_stream_follows_the_decoding_flag() {
  auto probe = probe_of({"bothways", "neither", "decodeonly", "encodeonly", ""});
  svp::media::mark_audio_decoders(probe, kCodecList);
  assert(probe.audio_streams[0].has_decoder);
  assert(!probe.audio_streams[1].has_decoder);
  assert(probe.audio_streams[2].has_decoder);
  assert(!probe.audio_streams[3].has_decoder);
  assert(!probe.audio_streams[4].has_decoder);
}

void test_probe_json_changes_only_for_streams_without_a_decoder() {
  auto probe = probe_of({"bothways", "decodeonly"});
  const auto before = svp::media::media_probe_to_json(probe).dump();
  svp::media::mark_audio_decoders(probe, kCodecList);
  assert(svp::media::media_probe_to_json(probe).dump() == before);

  auto mixed = probe_of({"bothways", "neither"});
  svp::media::mark_audio_decoders(mixed, kCodecList);
  const auto streams = svp::media::media_probe_to_json(mixed).at("audio_streams");
  assert(!streams[0].contains("has_decoder"));
  assert(streams[1].at("has_decoder") == false);
}

void test_no_decodable_stream_stops() {
  auto probe = probe_of({"neither", ""});
  const auto message =
      failure([&] { svp::media::mark_audio_decoders(probe, kCodecList); });
  assert(says(message, "astream_0001 (neither)"));
  assert(says(message, "astream_0002"));
}

void test_an_undetermined_codec_stops() {
  auto unlisted = probe_of({"bothways", "newer"});
  assert(says(failure([&] { svp::media::mark_audio_decoders(unlisted, kCodecList); }),
              "astream_0002 (newer)"));
  // A name from the legend or a description is no listed codec.
  auto legend = probe_of({"="});
  assert(!failure([&] { svp::media::mark_audio_decoders(legend, kCodecList); }).empty());
  for (const char* list : {"", "Codecs:\n D..... = Decoding supported\n -------\n"}) {
    auto probe = probe_of({"bothways"});
    assert(says(failure([&] { svp::media::mark_audio_decoders(probe, list); }),
                "cannot determine"));
  }
}

// A probe JSON that leaves the codec out says nothing; one that leaves it
// empty says that FFprobe could not identify it.
void test_an_unstated_codec_stops() {
  auto written = probe_of({"bothways", ""});
  for (auto& stream : written.audio_streams) stream.timing.timebase = {1, 48000};
  auto json = svp::media::media_probe_to_json(written);
  auto unidentified = svp::media::parse_media_probe_json(json, "probe");
  json.at("audio_streams")[1].erase("codec_name");
  auto unstated = svp::media::parse_media_probe_json(json, "probe");
  assert(says(failure([&] { svp::media::mark_audio_decoders(unstated, kCodecList); }),
              "astream_0002"));
  svp::media::mark_audio_decoders(unidentified, kCodecList);
  assert(unidentified.audio_streams[0].has_decoder && !unidentified.audio_streams[1].has_decoder);
}

void test_an_ffmpeg_that_cannot_answer_stops() {
  for (const char* ffmpeg : {"/usr/bin/false", "/usr/bin/true", "/no/such/ffmpeg"}) {
    auto probe = probe_of({"bothways"});
    assert(says(failure([&] { svp::media::resolve_audio_decoders(probe, ffmpeg); }),
                "cannot determine"));
  }
}

void test_a_source_without_audio_asks_nothing() {
  svp::media::MediaProbe probe;
  svp::media::resolve_audio_decoders(probe, "/no/such/ffmpeg");
  assert(probe.audio_streams.empty());
}

}  // namespace

int main() {
  test_each_stream_follows_the_decoding_flag();
  test_probe_json_changes_only_for_streams_without_a_decoder();
  test_no_decodable_stream_stops();
  test_an_undetermined_codec_stops();
  test_an_unstated_codec_stops();
  test_an_ffmpeg_that_cannot_answer_stops();
  test_a_source_without_audio_asks_nothing();
  std::cout << "audio decoder availability tests passed\n";
  return 0;
}
