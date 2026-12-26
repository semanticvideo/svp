// The color staging artifact describes decoded frames only.
//
// 1. When no frame decodes, whatever the cause, there is no artifact: the
//    error names the source and the cause, and no frame is registered.
// 2. Every frame the artifact's frames, shots, scenes and color records name
//    is in the frame catalog. Needs a real ffmpeg ($SVP_FFMPEG or PATH), so it
//    runs only with kRealMediaFlag, as a CTest entry of its own that skips on
//    a first line starting "Skipping:".

#include "svp/media/media_ingest_plan.hpp"
#include "svp/media/media_probe.hpp"
#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/foundation_color_staging.hpp"
#include "svp/vision/frame_catalog.hpp"
#include "svp/vision/real_frame_color_sampling.hpp"
#include "svp/vision/shot_detection/shot_frames.hpp"
#include "svp/vision/shot_detection/shot_scenes.hpp"
#include "svp/vision/shot_detection/timeline_color_input.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

constexpr std::string_view kRealMediaFlag = "--real-media";

namespace fs = std::filesystem;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    std::exit(1);
  }
}

// The shape and video track timing of SVP_COLOR_FIXTURE_CLIP.
svp::media::MediaIngestPlan fixture_clip_plan() {
  svp::media::VideoStreamProbe stream;
  stream.id = "vstream_0001";
  stream.codec_name = "mpeg4";
  stream.width = 128;
  stream.height = 72;
  stream.pixel_aspect_ratio = {1, 1};
  stream.timing.timebase = {1, 1000000};
  stream.timing.start_pts = 0;
  stream.timing.duration_pts = 5909850;

  svp::media::MediaProbe probe;
  probe.format_name = "mov,mp4,m4a,3gp,3g2,mj2";
  probe.video_streams.push_back(std::move(stream));
  return svp::media::build_media_ingest_plan(fs::path(SVP_COLOR_FIXTURE_CLIP),
                                             std::move(probe));
}

void require_no_artifact(svp::media::MediaIngestPlan plan, const fs::path& ffmpeg,
                         const std::string& what) {
  svp::vision::FrameCatalog catalog;
  std::string error;
  try {
    (void)svp::vision::sample_source_colors(plan, ffmpeg, &catalog);
  } catch (const std::runtime_error& failure) {
    error = failure.what();
  }
  require(!error.empty(), what + ": must not yield an artifact");
  require(error.find(plan.source_path.string()) != std::string::npos,
          what + ": the error must name the source, got: " + error);
  const std::string cause =
      svp::vision::build_real_frame_color_sampling_input(plan, ffmpeg).skipped_reason;
  require(!cause.empty() && error.find(cause) != std::string::npos,
          what + ": the error must give the cause, got: " + error);
  require(catalog.entries().empty(), what + ": no frame may be registered");
}

void test_no_decoded_frame_yields_no_artifact() {
  require_no_artifact(fixture_clip_plan(), "/nonexistent-ffmpeg-binary", "missing ffmpeg");
  // Runs, exits 0 and decodes nothing.
  require_no_artifact(fixture_clip_plan(), "/usr/bin/true", "ffmpeg without output");

  svp::media::MediaIngestPlan unknown_duration = fixture_clip_plan();
  unknown_duration.primary_video_stream.timing.duration_pts.reset();
  require_no_artifact(std::move(unknown_duration), "/usr/bin/true", "unknown duration");
}

// The color records of the sampled frames, under one shot that stands for the
// whole source, as the timeline stage writes them when no shot is detected.
svp::vision::FoundationColorStagingArtifact whole_source_artifact(
    const svp::media::MediaIngestPlan& plan, const fs::path& ffmpeg,
    svp::vision::FrameCatalog& catalog) {
  namespace shots = svp::vision::shot_detection;
  const svp::vision::RealFrameSamplingResult sampled =
      svp::vision::sample_source_colors(plan, ffmpeg, &catalog);
  const std::vector<shots::TimelineShot> timeline_shots = shots::name_shot_frames(
      {}, sampled.input.frames, svp::vision::compute_media_duration_us(plan));
  const std::vector<shots::TimelineScene> scenes =
      shots::group_shots_into_scenes(timeline_shots, sampled.input.frames);
  return svp::vision::build_color_staging_artifact(
      plan, sampled, shots::timeline_color_input(sampled.input.frames, timeline_shots, scenes));
}

void test_artifact_names_only_decoded_frames(const fs::path& ffmpeg) {
  svp::vision::FrameCatalog catalog;
  const svp::vision::FoundationColorStagingArtifact artifact =
      whole_source_artifact(fixture_clip_plan(), ffmpeg, catalog);
  std::set<std::string> decoded;
  for (const auto& entry : catalog.entries()) decoded.insert(entry.frame_id);
  const auto all_decoded = [&](const auto& frame_ids) {
    return !frame_ids.empty() &&
           std::all_of(frame_ids.begin(), frame_ids.end(),
                       [&](const std::string& id) { return decoded.contains(id); });
  };

  const auto& sampling = artifact.sampling_input;
  require(!sampling.frames.empty() && !sampling.shots.empty() && !sampling.scenes.empty(),
          "a decodable source has frames, shots and scenes");
  for (const auto& frame : sampling.frames) {
    require(decoded.contains(frame.frame_id), "unregistered frame " + frame.frame_id);
  }
  for (const auto& shot : sampling.shots) {
    require(all_decoded(shot.frame_ids), shot.target_id + " names an unregistered frame");
  }
  for (const auto& scene : sampling.scenes) {
    require(all_decoded(scene.frame_ids), scene.target_id + " names an unregistered frame");
  }
  require(artifact.records.records.size() ==
              sampling.frames.size() + sampling.shots.size() + sampling.scenes.size(),
          "every frame, shot and scene has a color record");
  for (const auto& record : artifact.records.records) {
    require(all_decoded(record.target.frame_ids),
            record.color_observation_id + " names an unregistered frame");
  }

  const nlohmann::json json =
      svp::vision::foundation_color_staging_artifact_to_json(artifact);
  require(json.at("manifest").at("real_media_frame_decoding_run") == true,
          "the manifest reports the decode");
  require(json.at("manifest").at("frames_decoded") == sampling.frames.size(),
          "the manifest counts the decoded frames");
  require(json.at("colors").at("color_observations").size() ==
              artifact.records.records.size(),
          "the JSON exposes every color record");
  require(json.at("colors").at("color_absence").at("color_completed") == true,
          "the JSON exposes completed color processing");
  require(json.at("provenance").at("processors").at(0) == artifact.processor_provenance,
          "the JSON exposes the processor provenance");
}

int run_real_media_tests() {
  const char* configured = std::getenv("SVP_FFMPEG");
  const fs::path ffmpeg = configured != nullptr ? configured : "ffmpeg";
  if (!svp::vision::ffmpeg_executable_available(ffmpeg)) {
    std::cout << "Skipping: decoding the fixture clip needs ffmpeg ($SVP_FFMPEG or PATH)\n";
    return 0;
  }
  test_artifact_names_only_decoded_frames(ffmpeg);
  std::cout << "Foundation color staging real-media tests passed.\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && argv[1] == kRealMediaFlag) {
    return run_real_media_tests();
  }
  test_no_decoded_frame_yields_no_artifact();
  std::cout << "All foundation color staging tests passed.\n";
  return 0;
}
