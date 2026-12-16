#pragma once

// A build of a generated clip that stops after the audio stage, for tests of
// what that stage writes.

#include "model_cache_test_fixture.hpp"
#include "real_media_fixture.hpp"

#include "svp/builder/build_pipeline.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace svp::builder::test {

inline void expect(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error("expected: " + what);
}

inline std::string read_text(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  expect(input.good(), path.string() + " exists");
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

// One build that stops after the audio stage.
struct AudioBuild {
  BuildPipelineResult result;
  std::filesystem::path staging;
  std::filesystem::path output;

  [[nodiscard]] nlohmann::json audio_record() const {
    return nlohmann::json::parse(read_text(staging / "media/audio/audio_absence.json"));
  }
  [[nodiscard]] nlohmann::json foundation() const {
    return nlohmann::json::parse(read_text(output)).at("audio_foundation");
  }
};

inline AudioBuild build_audio(const RealMedia& media, const std::filesystem::path& clip) {
  const std::filesystem::path dir = clip.parent_path() / clip.stem();
  std::filesystem::create_directories(dir);
  AudioBuild build{.result = {}, .staging = dir / "staging", .output = dir / "output.json"};
  BuildPipelineOptions options;
  options.source_path = clip.string();
  options.ffmpeg_path = media.ffmpeg.string();
  options.ffprobe_path = media.ffprobe.string();
  options.output_path = build.output;
  options.staging_dir = build.staging;
  options.model_cache_dir = write_embedding_model_cache(dir / "model-cache");
  options.stop_after = BuildStage::audio;
  options.force_single_speaker = true;
  options.quiet = true;
  build.result = BuildPipeline{}.run(options);
  return build;
}

}  // namespace svp::builder::test
