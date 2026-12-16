// Faces of a run's windows, from each window's encoded outcome to the
// capture result: the codec returns what it was given, the reduction takes
// windows in order, registers the frames the faces are in, and refuses a
// window that came back without its faces.

#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_sampling.hpp"
#include "svp/vision/visual_entity_window_codec.hpp"
#include "svp/vision/visual_entity_window_reduction.hpp"

#include <cstdint>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace svp::vision;
using namespace svp::vision::face_capture;

constexpr FrameSize kFaceFrame{1920, 1080};
constexpr FrameSize kRaster{640, 360};
constexpr std::int64_t kDurationUs = 45'000'000;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

FaceObservation observation(double left) {
  FaceObservation face;
  face.box = {left, 200.0, left + 100.25, 330.5};
  face.confidence = 0.912345;
  for (std::size_t index = 0; index < face.landmarks.size(); ++index) {
    face.landmarks[index] = {left + 10.0 * static_cast<double>(index), 1.0 / 3.0};
  }
  face.matcher_vector.assign(kMatcherVectorLength, 0.0F);
  face.matcher_vector.front() = 1.0F;
  face.snapshot_jpeg = {0xFF, 0xD8, 0x00, 0xFF, 0xD9};
  return face;
}

VisualEntityPipelineOptions faces_only_options() {
  VisualEntityPipelineOptions options;
  options.quality = VisualTrackingQuality::off;
  options.faces.emplace();
  options.faces->shots = {{"shot_000001", 0, kDurationUs}};
  return options;
}

VisualEntityPipelinePlan faces_only_plan() {
  VisualEntityPipelinePlan plan;
  plan.sampling = visual_entity_sampling_options(
      visual_tracking_quality_policy(kDefaultVisualTrackingQuality));
  plan.duration_us = kDurationUs;
  plan.windows = make_visual_entity_sampling_plan(kDurationUs, plan.sampling);
  plan.faces = FaceCaptureParameters{
      .tracker_quality = std::string(visual_tracking_quality_name(kDefaultVisualTrackingQuality)),
      .sampling = make_face_sampling_plan(kDurationUs, plan.sampling),
      .source_display = kFaceFrame,
      .face_frame = kFaceFrame};
  plan.face_raster = kRaster;
  return plan;
}

DecoderFrameTime decoder_time_at(std::int64_t timestamp_us) {
  return {.pts = timestamp_us + 1, .timebase = {1, 1'000'000}, .seek_us = 0};
}

// One face, in the same place in every sample of the window.
VisualEntityWindowOutcome window_outcome(const VisualEntityPipelinePlan& plan,
                                         std::size_t window_index) {
  VisualEntityWindowOutcome outcome;
  outcome.status = VisualEntityWindowStatus::faces_only;
  outcome.faces.emplace();
  for (const FaceSample& sample : face_samples_of_window(plan.faces->sampling, window_index)) {
    outcome.faces->samples.push_back({.timestamp_us = sample.timestamp_us,
                                      .decoder_time = decoder_time_at(sample.timestamp_us),
                                      .detections_over_cap = 0,
                                      .faces = {observation(50)}});
  }
  return outcome;
}

void the_codec_returns_what_it_was_given() {
  const auto plan = faces_only_plan();
  VisualEntityWindowOutcome outcome = window_outcome(plan, 1);
  outcome.faces->samples.front().detections_over_cap = 3;
  outcome.faces->samples.front().faces.push_back(observation(400));
  outcome.faces->samples.back().faces.clear();
  const auto bytes = encode_visual_entity_window_outcome(outcome);
  const auto decoded = decode_visual_entity_window_outcome(bytes);
  require(decoded.status == VisualEntityWindowStatus::faces_only && decoded.faces == outcome.faces,
          "a window's faces round trip");
  require(encode_visual_entity_window_outcome(decoded) == bytes, "to the same bytes");

  outcome.faces.reset();
  require(!decode_visual_entity_window_outcome(encode_visual_entity_window_outcome(outcome)).faces,
          "a window that captured no faces says so");
}

// A face that never moves in one shot is one appearance, though it crosses
// windows, and the frames it was found in are the only ones registered.
void windows_become_one_result() {
  const auto options = faces_only_options();
  const auto plan = faces_only_plan();
  require(plan.windows.size() > 1, "the run has several windows");
  FrameCatalog catalog;
  std::vector<std::size_t> asked;
  const auto result = reduce_visual_entity_windows(
      options, plan, {}, {.catalog = &catalog, .registered_while_decoding = false},
      [&](std::size_t index) {
        asked.push_back(index);
        return window_outcome(plan, index);
      });
  require(asked.size() == plan.windows.size(), "each window is asked for once");
  for (std::size_t index = 0; index < asked.size(); ++index) {
    require(asked[index] == index, "in window order");
  }
  const auto& samples = plan.faces->sampling.samples;
  require(result.faces.has_value() && result.faces->samples_planned == samples.size() &&
              result.faces->samples_examined == samples.size() &&
              result.faces->uncovered_spans.empty(),
          "every sample was examined");
  require(result.faces->appearances.size() == 1 &&
              result.faces->appearances.front().detections.size() == samples.size() &&
              result.faces->appearances.front().snapshots.size() == kSnapshotsPerAppearance,
          "one face is one appearance across windows");
  const auto entries = catalog.entries();
  require(entries.size() == samples.size(), "one frame per face sample");
  for (std::size_t index = 0; index < entries.size(); ++index) {
    require(entries[index].timestamp_us == samples[index].timestamp_us &&
                entries[index].sources ==
                    std::set<FrameSource>{{kFaceCaptureFramePurpose,
                                           decoder_time_at(samples[index].timestamp_us)}},
            "and it is the sample's");
  }
}

// With tracking on, a frame both stages looked at names both.
void a_tracked_frame_names_the_faces_too() {
  auto options = faces_only_options();
  options.quality = kDefaultVisualTrackingQuality;
  options.assembly.artifact_sink = [](const auto&, const auto&) {};
  const auto plan = faces_only_plan();
  FrameCatalog catalog;
  (void)reduce_visual_entity_windows(
      options, plan, {}, {.catalog = &catalog, .registered_while_decoding = false},
      [&](std::size_t index) {
        auto outcome = window_outcome(plan, index);
        outcome.status = VisualEntityWindowStatus::tracker_failed;
        for (const std::int64_t timestamp_us : plan.windows[index].timestamps_us) {
          outcome.decoded_timestamps_us.push_back(timestamp_us);
          outcome.decoder_times.push_back(decoder_time_at(timestamp_us));
        }
        return outcome;
      });
  std::size_t with_faces = 0;
  for (const auto& entry : catalog.entries()) {
    const DecoderFrameTime time = decoder_time_at(entry.timestamp_us);
    require(entry.sources.contains({kVisualEntityTrackingFramePurpose, time}),
            "the tracker's frames are named");
    if (entry.sources.contains({kFaceCaptureFramePurpose, time})) ++with_faces;
  }
  require(with_faces == plan.faces->sampling.samples.size(), "and so are the faces' frames");
}

void a_window_without_its_faces_fails() {
  const auto options = faces_only_options();
  const auto plan = faces_only_plan();
  bool failed = false;
  try {
    (void)reduce_visual_entity_windows(options, plan, {}, {}, [&](std::size_t index) {
      auto outcome = window_outcome(plan, index);
      if (index + 1 == plan.windows.size()) outcome.faces.reset();
      return outcome;
    });
  } catch (const FaceCaptureError&) {
    failed = true;
  }
  require(failed, "a window that lost its faces fails the run");
}

// A window that did not decode leaves a gap the result names, and nothing
// links across it.
void a_window_that_did_not_decode_is_uncovered() {
  const auto options = faces_only_options();
  const auto plan = faces_only_plan();
  const auto result =
      reduce_visual_entity_windows(options, plan, {}, {}, [&](std::size_t index) {
        auto outcome = window_outcome(plan, index);
        if (index == 1) outcome.faces->samples.clear();
        return outcome;
      });
  const auto missing = face_samples_of_window(plan.faces->sampling, 1);
  require(result.faces->samples_examined == result.faces->samples_planned - missing.size() &&
              result.faces->uncovered_spans.size() == 1 &&
              result.faces->uncovered_spans.front().start_us == missing.front().timestamp_us,
          "the gap is recorded");
  require(result.faces->appearances.size() == 2, "the face before and after it is two appearances");
}

}  // namespace

int main() {
  try {
    the_codec_returns_what_it_was_given();
    windows_become_one_result();
    a_tracked_frame_names_the_faces_too();
    a_window_without_its_faces_fails();
    a_window_that_did_not_decode_is_uncovered();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  std::cout << "All face window reduction tests passed.\n";
  return 0;
}
