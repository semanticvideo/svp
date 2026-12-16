// What a frame record says about the source frames behind it (RC2 §12.1).

#include "svp/package/frame_source_identity.hpp"
#include "svp/package/timeline_writer.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using nlohmann::json;
using svp::vision::DecoderFrameTime;

constexpr svp::media::Rational kTimebase{1, 30000};

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

svp::media::MediaIngestPlan plan() {
  svp::media::MediaIngestPlan result;
  result.primary_video_stream.id = "vstream_0001";
  result.primary_video_stream.timing.timebase = kTimebase;
  return result;
}

DecoderFrameTime at(std::int64_t pts, std::int64_t seek_us = 0) {
  return {.pts = pts, .timebase = kTimebase, .seek_us = seek_us};
}

svp::vision::FrameCatalog catalog() {
  svp::vision::FrameCatalog frames;
  using namespace svp::vision;
  // Two stages got one source frame through different seeks, a third another.
  (void)frames.register_frame(100'000, kVisualEntityTrackingFramePurpose, true, at(3003));
  (void)frames.register_frame(100'000, kOcrFramePurpose, false, at(1002, 100'000));
  (void)frames.register_frame(100'000, kColorFramePurpose, false, at(1002, 100'000));
  // A decoder that stated no time, and one that read another stream.
  (void)frames.register_frame(200'000, kOcrFramePurpose);
  (void)frames.register_frame(300'000, kOcrFramePurpose, false,
                              DecoderFrameTime{.pts = 1, .timebase = {1, 600}, .seek_us = 0});
  return frames;
}

void the_record_lists_each_source_frame_once() {
  const auto entries = catalog().entries();
  require(svp::package::frame_source_identity(entries.at(0), plan()) ==
              json{{"version", "frame_source_identity_v1"},
                   {"pts_us_basis", "requested_sample_time"},
                   {"source_frames",
                    {{{"pts", 3003},
                      {"timebase", "1/30000"},
                      {"pts_us", 100'100},
                      {"sampled_by", {"visual_entity_tracking"}}},
                     {{"pts", 4002},
                      {"timebase", "1/30000"},
                      {"pts_us", 133'400},
                      {"sampled_by", {"color", "ocr"}}}}}},
          "source frames are in order, each with the stages that used it");
  for (const std::size_t unknown : {std::size_t{1}, std::size_t{2}}) {
    require(svp::package::frame_source_identity(entries.at(unknown), plan())
                .at("source_frames")
                .empty(),
            "an unknown time is left out");
  }
}

void every_frame_record_has_one() {
  const fs::path staging = fs::temp_directory_path() / "svp-frame-source-identity";
  fs::remove_all(staging);
  fs::create_directories(staging / "timeline");
  // A record the timeline stage wrote before the last stage decoded.
  std::ofstream(staging / "timeline" / "frames.jsonl")
      << json{{"id", "frame_000001"}, {"pts_us", 100'000}, {"shot_id", "shot_000001"}}.dump()
      << '\n';
  const auto frames = catalog();
  require(svp::package::rewrite_frames_jsonl(staging, plan(), frames) == 3, "three frames");
  std::ifstream input(staging / "timeline" / "frames.jsonl");
  std::string line;
  std::size_t index = 0;
  while (std::getline(input, line)) {
    const json record = json::parse(line);
    const auto entry = frames.entries().at(index++);
    require(record.at("pts_us") == entry.timestamp_us, "pts_us stays the sampling time");
    require(record.at("source_identity") == svp::package::frame_source_identity(entry, plan()),
            "with the source frames next to it");
  }
  require(index == 3, "every record is checked");
  fs::remove_all(staging);
}

void the_stage_names_are_in_order() {
  const auto& stages = svp::package::kFrameSamplingStages;
  require(std::is_sorted(stages.begin(), stages.end()), "the known stages are sorted");
}

}  // namespace

int main() {
  try {
    the_record_lists_each_source_frame_once();
    every_frame_record_has_one();
    the_stage_names_are_in_order();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  std::cout << "All frame source identity tests passed.\n";
  return 0;
}
