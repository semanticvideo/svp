#include "svp/vision/face_capture/face_capture_parameters.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_geometry.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"
#include "svp/vision/face_capture/face_sampling.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace svp::vision;
using namespace svp::vision::face_capture;

constexpr std::array kQualities{VisualTrackingQuality::low, VisualTrackingQuality::medium,
                                VisualTrackingQuality::high};

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

VisualEntitySamplingOptions sampling(VisualTrackingQuality quality) {
  return visual_entity_sampling_options(visual_tracking_quality_policy(quality));
}

// Any duration at any quality: samples are tracker samples, each owned by one
// window, in order, never further apart than the policy allows, and the video
// is covered to its last tracker sample.
void samples_cover_the_video() {
  for (const auto quality : kQualities) {
    const auto options = sampling(quality);
    const std::int64_t advance = options.window_duration_us - options.window_overlap_us;
    for (const std::int64_t duration :
         {std::int64_t{1}, options.sample_interval_us, options.window_duration_us, advance + 1,
          advance * 3 + options.sample_interval_us, advance * 7 + 1'234'567}) {
      const FaceSamplingPlan plan = make_face_sampling_plan(duration, options);
      require(plan.sample_interval_us <= kMaxSampleIntervalUs, "stride fits the interval");
      require(plan.sample_interval_us + options.sample_interval_us > kMaxSampleIntervalUs,
              "stride is the largest that fits");
      require(plan.samples.empty() == plan.windows.empty(), "a window has a sample");
      for (std::size_t index = 0; index < plan.samples.size(); ++index) {
        const FaceSample& sample = plan.samples[index];
        const auto& window = plan.windows.at(sample.window_index);
        require(window.timestamps_us.at(sample.output_ordinal) == sample.timestamp_us,
                "a face sample is a tracker sample");
        require(find_face_sample(plan, sample.timestamp_us) == index, "a sample is found");
        if (index == 0) continue;
        const std::int64_t gap = sample.timestamp_us - plan.samples[index - 1].timestamp_us;
        require(gap > 0 && gap <= plan.sample_interval_us, "neighbors are within one interval");
      }
      std::size_t listed = 0;
      for (std::size_t window = 0; window < plan.windows.size(); ++window) {
        const auto samples = face_samples_of_window(plan, window);
        require(!samples.empty() &&
                    samples.front().timestamp_us == plan.windows[window].timestamps_us.front(),
                "a window starts with a face sample");
        listed += samples.size();
      }
      require(listed == plan.samples.size(), "every sample has one window");
      if (!plan.samples.empty()) {
        const std::int64_t left =
            plan.windows.back().timestamps_us.back() - plan.samples.back().timestamp_us;
        require(left >= 0 && left < plan.sample_interval_us, "the end is covered");
      }
    }
  }
  bool rejected = false;
  try {
    (void)face_sample_stride(0);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  require(rejected, "a zero interval is rejected");
}

void frames_keep_the_display_shape() {
  svp::media::SourceDisplayGeometry source{.stored_width = 1440, .stored_height = 1080};
  source.pixel_aspect_ratio = {4, 3};
  const FrameSize wide = source_display_size(svp::media::compute_display_geometry(source));
  require(wide == FrameSize{1920, 1080}, "wide pixels stretch the width");
  source.pixel_aspect_ratio = {3, 4};
  const FrameSize tall = source_display_size(svp::media::compute_display_geometry(source));
  require(tall == FrameSize{1440, 1440}, "tall pixels stretch the height");
  source.pixel_aspect_ratio = {1, 1};
  source.rotation_degrees = 90;
  const FrameSize turned = source_display_size(svp::media::compute_display_geometry(source));
  require(turned == FrameSize{1080, 1440}, "a rotated source stands upright");

  require(face_frame_size(wide) == wide, "a small frame is not enlarged");
  const FrameSize reduced = face_frame_size({kFaceFrameLongEdgePx, kFaceFrameLongEdgePx * 2});
  require(reduced == FrameSize{kFaceFrameLongEdgePx / 2, kFaceFrameLongEdgePx},
          "a large frame keeps its shape");
}

void boxes_are_recorded_inside_the_frame() {
  const FrameSize frame{1920, 1080};
  const FrameSize raster{640, 360};
  require(!cut_to_frame({-20, 10, 0, 40}, frame), "a box beside the frame is no box");
  require(!cut_to_frame({std::nan(""), 10, 40, 40}, frame), "a box without numbers is no box");
  const auto cut = cut_to_frame({-12.5, 1000.2, 90.5, 1100}, frame);
  require(cut && *cut == FaceBox{0, 1000.2, 90.5, 1080}, "a box is cut to the frame");

  const auto px = recorded_box_px(*cut, frame, raster);
  require(px == std::array<std::int64_t, 4>{0, 333, 31, 360}, "raster box covers the box");
  const auto norm = recorded_box_norm(*cut, frame);
  require(norm[0] == 0.0 && norm[1] == 0.926111 && norm[2] == 0.047135 && norm[3] == 1.0,
          "normalized box has six decimals");
  const auto corner = recorded_box_px({1919.5, 1079.5, 1920, 1080}, frame, raster);
  require(corner == std::array<std::int64_t, 4>{639, 359, 640, 360},
          "a box at the corner keeps its area");

  require(box_iou({0, 0, 10, 10}, {20, 0, 30, 10}) == 0.0, "apart boxes do not overlap");
  require(std::abs(box_iou({0, 0, 10, 10}, {5, 0, 15, 10}) - 1.0 / 3.0) < 1e-12, "half overlap");
  require(source_display_height({0, 0, 1, 30}, {3840, 2160}, {7680, 4320}) == 60.0,
          "height is in source pixels");
}

void snapshots_surround_the_box() {
  const FrameSize frame{1920, 1080};
  const FaceBox box{100.4, 200.6, 163.1, 287.3};
  const SnapshotSquare square = snapshot_square(box);
  const double longer = box.height();
  require(square.side >= longer * 1.5 && square.side < longer * 1.5 + 1, "the side is rounded up");
  require(square.x0 <= box.x0 && square.y0 <= box.y0 &&
              static_cast<double>(square.x0 + square.side) >= box.x1 &&
              static_cast<double>(square.y0 + square.side) >= box.y1,
          "the square holds the box");
  const auto norm = recorded_crop_box_norm(square, frame);
  require(std::abs(norm[2] * frame.width - static_cast<double>(square.x0 + square.side)) < 0.01,
          "the square is recorded");

  FaceLandmarks landmarks{};
  landmarks[0] = {static_cast<double>(square.x0), static_cast<double>(square.y0)};
  landmarks[1] = {static_cast<double>(square.x0 + square.side),
                  static_cast<double>(square.y0 + square.side)};
  const FaceLandmarks recorded = recorded_landmarks_px(landmarks, square);
  require(recorded[0] == FacePoint{0, 0} && recorded[1] == FacePoint{kSnapshotEdgePx,
                                                                    kSnapshotEdgePx},
          "points move with the square");
}

void names_have_one_number() {
  require(face_appearance_id(7) == "faceapp_000007", "appearance");
  require(face_entity_id(7) == "entity_face_000007", "entity");
  require(face_track_id(1'234'567) == "track_face_1234567", "track");
  require(face_detection_id(7, 12) == "facedet_000007_000012", "detection");
  require(face_snapshot_entry(7, 3) == "entities/face_snapshots/facesnap_000007_3.jpg",
          "snapshot file");
}

void parameters_round_trip() {
  for (const auto quality : kQualities) {
    FaceCaptureParameters parameters;
    parameters.tracker_quality = std::string(visual_tracking_quality_name(quality));
    parameters.sampling = make_face_sampling_plan(61'234'567, sampling(quality));
    parameters.source_display = {7680, 4320};
    parameters.face_frame = face_frame_size(parameters.source_display);
    const nlohmann::json value = face_capture_parameters_to_json(parameters);
    const FaceCaptureParameters read =
        face_capture_parameters_from_json(nlohmann::json::parse(value.dump()));
    require(read.sampling.samples == parameters.sampling.samples, "the plan is rebuilt");
    require(read.face_frame == parameters.face_frame, "the face frame is rebuilt");
    for (const auto& [key, member] : value.items()) {
      nlohmann::json changed = value;
      changed[key] = member.is_number() ? nlohmann::json(member.get<std::int64_t>() + 1)
                                        : nlohmann::json::object();
      nlohmann::json missing = value;
      missing.erase(key);
      for (const auto& bad : {changed, missing}) {
        bool rejected = false;
        try {
          (void)face_capture_parameters_from_json(bad);
        } catch (const FaceCaptureParametersError&) {
          rejected = true;
        }
        require(rejected, "a changed or missing " + key + " is rejected");
      }
    }
  }
}

}  // namespace

int main() {
  try {
    samples_cover_the_video();
    frames_keep_the_display_shape();
    boxes_are_recorded_inside_the_frame();
    snapshots_surround_the_box();
    names_have_one_number();
    parameters_round_trip();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
