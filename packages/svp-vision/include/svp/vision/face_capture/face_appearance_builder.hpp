#pragma once

// Links the faces of neighboring samples into appearances (RC2 §13.5.2
// Linking and Snapshots) as windows arrive in order, numbers them, and keeps
// each one's pictures. The matcher vectors end here: the result has none.

#include "svp/vision/face_capture/face_geometry.hpp"
#include "svp/vision/face_capture/face_sampling.hpp"
#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace svp::vision::face_capture {

// One record of timeline/shots.jsonl, [start_us, end_us).
struct FaceShot {
  std::string id;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

struct FaceDetectionEntry {
  std::int64_t sample_time_us = 0;
  FaceBox box;
  double confidence = 0.0;
};

struct FaceSnapshotEntry {
  // Position in the appearance's detections.
  std::size_t detection_index = 0;
  FaceLandmarks landmarks;
  std::vector<std::uint8_t> jpeg;
};

struct FaceAppearance {
  std::string shot_id;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  // In time order.
  std::vector<FaceDetectionEntry> detections;
  // In rank order.
  std::vector<FaceSnapshotEntry> snapshots;
};

struct UncoveredSpan {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;

  bool operator==(const UncoveredSpan&) const = default;
};

struct FaceCaptureResult {
  // In number order: appearance N is element N - 1.
  std::vector<FaceAppearance> appearances;
  std::size_t samples_planned = 0;
  std::size_t samples_examined = 0;
  std::size_t shots_without_sample = 0;
  // From each first planned sample that was not examined to the next one that
  // was, or to the end of the video.
  std::vector<UncoveredSpan> uncovered_spans;
  std::size_t detections_over_cap = 0;
};

class FaceAppearanceBuilder {
 public:
  // `plan` must outlive the builder. `shots` are in time order and cover
  // every planned sample. `face_frame` is the size the boxes are in and
  // `raster` the canonical analysis raster, both needed for the numbering
  // order.
  FaceAppearanceBuilder(const FaceSamplingPlan& plan, std::vector<FaceShot> shots,
                        FrameSize face_frame, FrameSize raster);
  ~FaceAppearanceBuilder();
  FaceAppearanceBuilder(const FaceAppearanceBuilder&) = delete;
  FaceAppearanceBuilder& operator=(const FaceAppearanceBuilder&) = delete;

  // Takes the next window. Throws std::logic_error when `window_index` is not
  // the next window, and FaceCaptureError for a sample the plan does not give
  // that window, a sample outside every shot, or a malformed observation.
  void append(std::size_t window_index, FaceWindowOutcome outcome);

  // Valid once every window was appended.
  [[nodiscard]] FaceCaptureResult finish();

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace svp::vision::face_capture
