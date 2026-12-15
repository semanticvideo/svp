// An audio stream FFmpeg has no decoder for is recorded and left out; one
// whose decoder refuses the data still fails its extraction. The clips are
// generated (two_audio_stream_clip.hpp).

#include "model_cache_test_fixture.hpp"
#include "real_media_fixture.hpp"
#include "two_audio_stream_clip.hpp"

#include "svp/builder/build_pipeline.hpp"
#include "svp/media/media_probe.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {

namespace fs = std::filesystem;
using svp::builder::test::PcmStreamPosition;
using svp::builder::test::RealMedia;
using Json = nlohmann::json;

void expect(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error("expected: " + what);
}

std::string read_text(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  expect(input.good(), path.string() + " exists");
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

// One build that stops after the audio stage.
struct AudioBuild {
  svp::builder::BuildPipelineResult result;
  fs::path staging;
  fs::path output;

  [[nodiscard]] Json audio_record() const {
    return Json::parse(read_text(staging / "media/audio/audio_absence.json"));
  }
  [[nodiscard]] Json foundation() const {
    return Json::parse(read_text(output)).at("audio_foundation");
  }
};

AudioBuild build_audio(const RealMedia& media, const fs::path& clip) {
  const fs::path dir = clip.parent_path() / clip.stem();
  fs::create_directories(dir);
  AudioBuild build{.result = {}, .staging = dir / "staging", .output = dir / "output.json"};
  svp::builder::BuildPipelineOptions options;
  options.source_path = clip.string();
  options.ffmpeg_path = media.ffmpeg.string();
  options.ffprobe_path = media.ffprobe.string();
  options.output_path = build.output;
  options.staging_dir = build.staging;
  options.model_cache_dir = svp::builder::test::write_embedding_model_cache(dir / "model-cache");
  options.stop_after = svp::builder::BuildStage::audio;
  options.force_single_speaker = true;
  options.quiet = true;
  build.result = svp::builder::BuildPipeline{}.run(options);
  return build;
}

void copy_streams(const RealMedia& media, const fs::path& from, const fs::path& to,
                  const std::string& maps) {
  const std::string command = "\"" + media.ffmpeg.string() + "\" -nostdin -loglevel error -y -i \"" +
                              from.string() + "\" " + maps + " -c copy \"" + to.string() + "\"";
  expect(std::system(command.c_str()) == 0, to.string() + " is written");
}

bool has_extraction_failure(const Json& foundation) {
  const Json& streams = foundation.at("audio_extraction").at("execution").at("original_streams");
  return std::any_of(streams.begin(), streams.end(),
                     [](const Json& stream) { return stream.at("success") == false; });
}

// The stream as the probe describes it, in the record's form.
Json probed_record(const RealMedia& media, const fs::path& clip, std::size_t ordinal) {
  const auto probe = svp::media::probe_media_with_ffprobe(clip, media.ffprobe);
  const auto& stream = probe.audio_streams.at(ordinal);
  Json record = {{"source_audio_stream_id", stream.id}, {"source_stream_index", stream.index}};
  if (!stream.codec_name.empty()) record["codec_name"] = stream.codec_name;
  if (stream.channels > 0) record["channels"] = stream.channels;
  if (stream.sample_rate > 0) record["sample_rate"] = stream.sample_rate;
  return record;
}

// The decodable stream's audio is what the same clip without the other
// stream gives, whichever of the two comes first.
void test_undecodable_stream_is_recorded(const RealMedia& media, const fs::path& dir,
                                         PcmStreamPosition position) {
  const bool first = position == PcmStreamPosition::first;
  const fs::path clip = dir / (first ? "undecodable-first.mov" : "undecodable-second.mov");
  svp::builder::test::write_two_audio_stream_clip(media, clip, position,
                                                  svp::builder::test::kUndecodableTag);
  const AudioBuild build = build_audio(media, clip);
  expect(build.result.exit_code == 0, "the build succeeds: " + build.result.error_message);
  expect(!has_extraction_failure(build.foundation()), "every planned extraction succeeds");

  const Json audio = build.audio_record();
  expect(audio.at("undecodable_audio_streams") ==
             Json::array({probed_record(media, clip, first ? 0 : 1)}),
         "the undecodable stream is recorded as probed: " + audio.dump());
  expect(audio.at("source_audio_stream_count") == 2, "both source streams are counted");
  expect(audio.at("original_audio_stream_ids") ==
             Json::array({first ? "astream_0002" : "astream_0001"}),
         "only the decodable stream is extracted");
  expect(audio.at("microphone_analysis_refs").empty(), "one decodable stream makes no mix");

  // In the same container: FFmpeg copies its tags into the FLAC.
  const fs::path decodable_clip = dir / "decodable-only.mov";
  copy_streams(media, media.clip, decodable_clip, "-map 0");
  const AudioBuild alone = build_audio(media, decodable_clip);
  expect(!alone.audio_record().contains("undecodable_audio_streams"),
         "a source FFmpeg decodes in full has no such list");
  for (const char* file : {"analysis_mono_16k.wav", "original_stream_000.flac", "waveform.jsonl"}) {
    expect(read_text(build.staging / "media/audio" / file) ==
               read_text(alone.staging / "media/audio" / file),
           std::string(file) + " is the decodable stream's");
  }
  fs::remove_all(alone.staging);
}

void test_source_without_a_decodable_stream_stops(const RealMedia& media, const fs::path& dir) {
  const fs::path pair = dir / "pair.mov";
  svp::builder::test::write_two_audio_stream_clip(media, pair, PcmStreamPosition::first,
                                                  svp::builder::test::kPcmTag);
  const fs::path clip = dir / "undecodable-only.mov";
  copy_streams(media, pair, clip, "-map 0:v -map 0:a:0");
  svp::builder::test::rewrite_sample_entry_tag(clip, svp::builder::test::kPcmTag,
                                               svp::builder::test::kUndecodableTag);
  const AudioBuild build = build_audio(media, clip);
  expect(build.result.failure == svp::builder::BuildPipelineFailure::processing,
         "the build stops");
  expect(build.result.error_message.find("astream_0001") != std::string::npos,
         "the reason names the stream: " + build.result.error_message);
  expect(!fs::exists(build.output) && !fs::exists(build.staging / "media"), "nothing is written");
}

void test_damaged_stream_still_fails(const RealMedia& media, const fs::path& dir) {
  const fs::path clip = dir / "damaged.mov";
  svp::builder::test::write_two_audio_stream_clip(media, clip, PcmStreamPosition::second,
                                                  svp::builder::test::kDamagedTag);
  const AudioBuild build = build_audio(media, clip);
  expect(has_extraction_failure(build.foundation()), "the damaged stream's extraction fails");
  expect(!build.audio_record().contains("undecodable_audio_streams"),
         "a stream with a decoder is not recorded as undecodable");
}

}  // namespace

int main() {
  const fs::path dir = fs::temp_directory_path() / "svp-undecodable-audio-tests";
  fs::remove_all(dir);
  fs::create_directories(dir);
  const auto media = svp::builder::test::write_real_media(dir);
  if (!media) return 0;
  try {
    test_undecodable_stream_is_recorded(*media, dir, PcmStreamPosition::second);
    test_undecodable_stream_is_recorded(*media, dir, PcmStreamPosition::first);
    test_source_without_a_decodable_stream_stops(*media, dir);
    test_damaged_stream_still_fails(*media, dir);
  } catch (const std::exception& error) {
    std::cerr << "undecodable audio tests failed: " << error.what() << "\n";
    return 1;
  }
  fs::remove_all(dir);
  std::cout << "undecodable audio tests passed\n";
  return 0;
}
