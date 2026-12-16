#pragma once

// What face capture took from one tracking window: every face of every
// sample the window examined, before any sample is linked to another. The
// matcher vectors exist only here and in the appearance builder; nothing
// that outlives the build may hold them (RC2 §13.5.2).

#include "svp/vision/decoder_frame_time.hpp"
#include "svp/vision/face_capture/face_geometry.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

namespace svp::vision::face_capture {

// Values of one matcher vector (SFace).
inline constexpr std::size_t kMatcherVectorLength = 128;

// One face in one face frame.
struct FaceObservation {
  // Face-frame pixels, cut to the frame.
  FaceBox box;
  double confidence = 0.0;
  // Face-frame pixels, not cut.
  FaceLandmarks landmarks;
  // Unit length, kMatcherVectorLength values.
  std::vector<float> matcher_vector;
  // The snapshot of snapshot_square(box), as the package would store it.
  std::vector<std::uint8_t> snapshot_jpeg;

  bool operator==(const FaceObservation&) const = default;
};

struct FaceSampleOutcome {
  std::int64_t timestamp_us = 0;
  // The source frame behind the sample, when the decoder stated its time. A
  // sample of a tracked window leaves it to the tracker's own frame.
  std::optional<DecoderFrameTime> decoder_time;
  // Faces beyond kMaxDetectionsPerFrame, which are not listed.
  std::size_t detections_over_cap = 0;
  // In the detector's order: highest confidence first.
  std::vector<FaceObservation> faces;

  bool operator==(const FaceSampleOutcome&) const = default;
};

struct FaceWindowOutcome {
  // The window's planned samples that decoded, in time order; a planned
  // sample that is missing was not examined.
  std::vector<FaceSampleOutcome> samples;

  bool operator==(const FaceWindowOutcome&) const = default;
};

// A face step that cannot finish: a model that does not load or run, or a
// picture that cannot be made. It fails the build (RC2 §18.4 rule 3).
class FaceCaptureError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

}  // namespace svp::vision::face_capture
