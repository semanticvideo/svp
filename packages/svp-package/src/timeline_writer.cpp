#include "svp/package/timeline_writer.hpp"
#include "svp/package/frame_source_identity.hpp"
#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/frame_catalog.hpp"
#include "svp/vision/source_frame_id.hpp"
#include <fstream>
#include <iomanip>
#include <sstream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <cmath>
#include <nlohmann/json.hpp>

namespace svp::package {
namespace {

std::vector<nlohmann::json> read_jsonl(const std::filesystem::path& path) {
  std::vector<nlohmann::json> records;
  if (!std::filesystem::exists(path)) {
    return records;
  }
  std::ifstream input(path);
  if (!input) {
    return records;
  }
  std::string line;
  while (std::getline(input, line)) {
    if (line.empty()) {
      continue;
    }
    try {
      records.push_back(nlohmann::json::parse(line));
    } catch (...) {
    }
  }
  return records;
}

void write_jsonl(const std::filesystem::path& path,
                 const std::vector<nlohmann::json>& records) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream output(path);
  for (const nlohmann::json& record : records) {
    output << record.dump() << "\n";
  }
}

constexpr const char* kProcessorId = "processor_timeline_generator_0001";
// Shots from the every-frame scan (svp/vision/shot_detection).
constexpr const char* kDetectedShotMethod = "dense_scan_shot_detection";
// One shot over the whole source, when the scan detected none.
constexpr const char* kWholeSourceShotMethod = "whole_source_single_shot";

std::string string_value(const nlohmann::json& record, const char* key) {
  const auto iterator = record.find(key);
  if (iterator == record.end() || !iterator->is_string()) {
    return {};
  }
  return iterator->get<std::string>();
}

} // namespace

TimelineWriteSummary write_timeline_artifacts(
    const std::filesystem::path& staging_dir,
    const svp::media::MediaIngestPlan& plan,
    const TimelineRecords& records) {
  namespace shots = svp::vision::shot_detection;
  TimelineWriteSummary summary;

  // Shots run from zero to the probed duration: the video stream's, or the
  // container's when the stream has none. Color sampling reads no frame when
  // neither is known, so a missing duration here is the caller's error.
  const std::int64_t duration_us = svp::vision::compute_media_duration_us(plan);
  if (duration_us <= 0) {
    throw std::invalid_argument("timeline needs the source's video duration");
  }
  if (records.shots.empty() || records.shots.front().start_us != 0 ||
      records.shots.back().end_us != duration_us) {
    throw std::invalid_argument("timeline shots must cover the source from 0 to its duration");
  }

  std::vector<nlohmann::json> shot_records;
  shot_records.reserve(records.shots.size());
  for (const shots::TimelineShot& shot : records.shots) {
    nlohmann::json shot_rec = {
        {"id", shot.id},
        {"start_us", shot.start_us},
        {"end_us", shot.end_us},
        {"start_frame_id", shot.start_frame_id},
        {"end_frame_id", shot.end_frame_id},
        {"cut_type_in", shots::cut_type_name(shot.cut_in)},
        {"cut_type_out", shots::cut_type_name(shot.cut_out)},
        {"processor_id", kProcessorId},
        {"method", records.shot_detection.is_null() ? kWholeSourceShotMethod
                                                    : kDetectedShotMethod}};
    // dominant_motion is left out: nothing measures camera motion
    // (RC2 §12.2).
    if (shot.visual_change_score.has_value()) {
      shot_rec["visual_change_score"] = *shot.visual_change_score;
    }
    if (shot.black_frame_ratio.has_value()) {
      shot_rec["black_frame_ratio"] = *shot.black_frame_ratio;
    }
    shot_records.push_back(std::move(shot_rec));
  }

  const std::filesystem::path timeline_dir = staging_dir / "timeline";
  write_jsonl(timeline_dir / "shots.jsonl", shot_records);
  summary.shots_written = true;
  summary.shot_count = shot_records.size();

  std::vector<nlohmann::json> scene_records;
  scene_records.reserve(records.scenes.size());
  for (const shots::TimelineScene& scene : records.scenes) {
    std::vector<std::string> shot_ids;
    for (const std::size_t member : scene.shots) {
      shot_ids.push_back(records.shots.at(member).id);
    }
    scene_records.push_back({
        {"id", scene.id},
        {"start_us", scene.start_us},
        {"end_us", scene.end_us},
        {"shot_ids", shot_ids},
        {"dominant_color_summary_ref", "colors/color_summary.json"},
        {"audio_continuity_score", 1.0},
        {"visual_continuity_score", scene.visual_continuity_score},
        {"transcript_topic_shift_score", 0.0},
        {"processor_id", kProcessorId},
        {"method", shots::kSceneGroupingMethod}});
  }

  write_jsonl(timeline_dir / "scenes.jsonl", scene_records);
  summary.scenes_written = true;
  summary.scene_count = scene_records.size();

  // A frame record names the shot and scene of the picture it holds: the
  // source frame its decode found (RC2 §12.1), which a seek can place after
  // the requested time, or the requested time when that frame is unknown.
  const auto picture_time = [&](const svp::vision::ColorRasterFrame& frame) {
    if (frame.source_frame) {
      if (const auto time =
              svp::vision::source_frame_time(*frame.source_frame, plan.primary_video_stream)) {
        return time->pts_us;
      }
    }
    return frame.timestamp_us;
  };
  const auto shot_at = [&](std::int64_t time_us) -> std::string {
    for (const shots::TimelineShot& shot : records.shots) {
      if (time_us >= shot.start_us && time_us < shot.end_us) return shot.id;
    }
    return {};
  };
  const auto scene_at = [&](std::int64_t time_us) -> std::string {
    for (const shots::TimelineScene& scene : records.scenes) {
      if (time_us >= scene.start_us && time_us < scene.end_us) return scene.id;
    }
    return {};
  };

  // 4. Write frames.jsonl
  std::vector<nlohmann::json> frame_records;
  frame_records.reserve(records.frames.size());

  const std::string stream_id = plan.primary_video_stream.id.empty() ? "vstream_0001" : plan.primary_video_stream.id;

  const bool has_real_video = plan.primary_video_stream.width > 0;
  const std::int32_t src_w = has_real_video ? plan.primary_video_stream.width : 640;
  const std::int32_t src_h = has_real_video ? plan.primary_video_stream.height : 360;
  const std::int32_t rot = has_real_video ? plan.primary_video_stream.rotation_degrees : 0;
  const std::int32_t analysis_w = has_real_video ? plan.canonical_raster.width : 640;
  const std::int32_t analysis_h = has_real_video ? plan.canonical_raster.height : 360;

  std::int32_t display_w = src_w;
  std::int32_t display_h = src_h;
  std::string par = "1:1";

  if (has_real_video) {
    display_w = plan.canonical_raster.display.oriented_width;
    display_h = plan.canonical_raster.display.oriented_height;
    par = std::to_string(plan.primary_video_stream.pixel_aspect_ratio.numerator) + ":" +
          std::to_string(plan.primary_video_stream.pixel_aspect_ratio.denominator);
  }

  for (std::size_t i = 0; i < records.frames.size(); ++i) {
    const auto& frame = records.frames[i];
    const std::string shot_id = shot_at(picture_time(frame));
    const std::string scene_id = scene_at(picture_time(frame));

    std::ostringstream pts_sec_oss;
    pts_sec_oss << std::fixed << std::setprecision(6) << (static_cast<double>(frame.timestamp_us) / 1000000.0);

    nlohmann::json frame_rec = {
        {"id", frame.frame_id},
        {"frame_index", i},
        {"source_stream_id", stream_id},
        {"pts_us", frame.timestamp_us},
        {"pts_sec", pts_sec_oss.str()},
        {"source_width", src_w},
        {"source_height", src_h},
        {"display_width", display_w},
        {"display_height", display_h},
        {"pixel_aspect_ratio", par},
        {"rotation_degrees_applied", rot},
        {"analysis_width", analysis_w},
        {"analysis_height", analysis_h}
    };
    if (!shot_id.empty()) {
      frame_rec["shot_id"] = shot_id;
    }
    if (!scene_id.empty()) {
      frame_rec["scene_id"] = scene_id;
    }

    frame_records.push_back(std::move(frame_rec));
  }

  write_jsonl(timeline_dir / "frames.jsonl", frame_records);
  summary.frames_written = true;
  summary.frame_count = frame_records.size();

  // Processor provenance, for the caller to stage
  summary.processor = {
      {"id", kProcessorId},
      {"name", "svp timeline generator"},
      {"version", "svp-timeline-generator-v2"},
      {"input_refs", {"media/media_000001"}},
      {"output_refs", {
          "timeline/frames.jsonl",
          "timeline/shots.jsonl",
          "timeline/scenes.jsonl"
      }},
      {"parameters", {
          {"shot_method", records.shot_detection.is_null() ? kWholeSourceShotMethod
                                                           : kDetectedShotMethod},
          {"shot_detection", records.shot_detection},
          {"shot_frames", "each shot's first and last frames, decoded at their own presentation times"},
          {"scene_method", shots::kSceneGroupingMethod},
          {"visual_continuity_score",
           "1 minus the mean registered color bucket coverage L1 distance between the first "
           "frames of consecutive shots in the scene, divided by its maximum of 2; 1 for a "
           "one-shot scene"},
          {"limitations",
           "dominant_motion is not written: the every-frame scan is too small a raster to "
           "measure camera motion. Scenes group shots by color only. audio_continuity_score "
           "and transcript_topic_shift_score are fixed values, not measurements."}
      }}
  };

  return summary;
}

std::size_t rewrite_frames_jsonl(
    const std::filesystem::path& staging_dir,
    const svp::media::MediaIngestPlan& plan,
    const svp::vision::FrameCatalog& frame_catalog) {
  const std::filesystem::path frames_path =
      staging_dir / "timeline" / "frames.jsonl";

  const auto existing = read_jsonl(frames_path);

  std::map<std::string, nlohmann::json> existing_by_id;
  for (const auto& rec : existing) {
    const std::string id = string_value(rec, "id");
    if (!id.empty()) {
      existing_by_id[id] = rec;
    }
  }

  const std::string stream_id =
      plan.primary_video_stream.id.empty() ? "vstream_0001" : plan.primary_video_stream.id;

  const bool has_real_video = plan.primary_video_stream.width > 0;
  const std::int32_t src_w = has_real_video ? plan.primary_video_stream.width : 640;
  const std::int32_t src_h = has_real_video ? plan.primary_video_stream.height : 360;
  const std::int32_t rot = has_real_video ? plan.primary_video_stream.rotation_degrees : 0;
  const std::int32_t analysis_w = has_real_video ? plan.canonical_raster.width : 640;
  const std::int32_t analysis_h = has_real_video ? plan.canonical_raster.height : 360;

  std::int32_t display_w = src_w;
  std::int32_t display_h = src_h;
  std::string par = "1:1";

  if (has_real_video) {
    display_w = plan.canonical_raster.display.oriented_width;
    display_h = plan.canonical_raster.display.oriented_height;
    par = std::to_string(plan.primary_video_stream.pixel_aspect_ratio.numerator) + ":" +
          std::to_string(plan.primary_video_stream.pixel_aspect_ratio.denominator);
  }

  std::vector<nlohmann::json> new_records;
  for (const auto& entry : frame_catalog.entries()) {
    auto it = existing_by_id.find(entry.frame_id);
    if (it != existing_by_id.end()) {
      nlohmann::json rec = it->second;
      rec["frame_index"] = entry.frame_index;
      rec[kFrameSourceIdentityField] = frame_source_identity(entry, plan);
      new_records.push_back(std::move(rec));
    } else {
      std::ostringstream pts_sec_oss;
      pts_sec_oss << std::fixed << std::setprecision(6)
                  << (static_cast<double>(entry.timestamp_us) / 1000000.0);

      nlohmann::json rec = {
          {"id", entry.frame_id},
          {"frame_index", entry.frame_index},
          {"source_stream_id", stream_id},
          {"pts_us", entry.timestamp_us},
          {"pts_sec", pts_sec_oss.str()},
          {"source_width", src_w},
          {"source_height", src_h},
          {"display_width", display_w},
          {"display_height", display_h},
          {"pixel_aspect_ratio", par},
          {"rotation_degrees_applied", rot},
          {"analysis_width", analysis_w},
          {"analysis_height", analysis_h},
          {kFrameSourceIdentityField, frame_source_identity(entry, plan)},
      };
      new_records.push_back(std::move(rec));
    }
  }

  write_jsonl(frames_path, new_records);
  return new_records.size();
}

} // namespace svp::package
