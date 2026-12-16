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
using svp::vision::SourceFrameId;

constexpr svp::media::Rational kTimebase{1, 30000};
constexpr std::int32_t kStreamIndex = 1;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

svp::media::MediaIngestPlan plan() {
  svp::media::MediaIngestPlan result;
  result.primary_video_stream.id = "vstream_0001";
  result.primary_video_stream.index = kStreamIndex;
  result.primary_video_stream.timing.timebase = kTimebase;
  return result;
}

SourceFrameId at(std::int64_t pts) {
  return {.stream_index = kStreamIndex, .pts = pts, .timebase = kTimebase};
}

svp::vision::FrameCatalog catalog() {
  svp::vision::FrameCatalog frames;
  using namespace svp::vision;
  // One stage got one source frame for this time, the two others another.
  (void)frames.register_frame(100'000, kVisualEntityTrackingFramePurpose, true, at(3003));
  (void)frames.register_frame(100'000, kOcrFramePurpose, false, at(4002));
  (void)frames.register_frame(100'000, kColorFramePurpose, false, at(4002));
  // A frame that is not known, and one of another stream.
  (void)frames.register_frame(200'000, kOcrFramePurpose);
  (void)frames.register_frame(300'000, kOcrFramePurpose, false,
                              SourceFrameId{.stream_index = 0, .pts = 9000, .timebase = kTimebase});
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
            "a frame that is not known to be the stream's is left out");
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
