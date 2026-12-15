#include "face_sample_check.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace svp::vision::face_capture {
namespace {

// How far from 1 the squared length of a unit vector of 128 rounded 32-bit
// values can be, with room to spare. Cosine similarity is read straight from
// the product, so a vector of another scale would change links.
constexpr double kUnitLengthTolerance = 1e-4;

bool is_unit_vector(const std::vector<float>& vector) {
  double squares = 0.0;
  for (const float value : vector) squares += static_cast<double>(value) * value;
  return vector.size() == kMatcherVectorLength &&
         std::abs(squares - 1.0) <= kUnitLengthTolerance;
}

const char* problem_of(const FaceObservation& face, const FrameSize& frame) {
  if (cut_to_frame(face.box, frame) != face.box) return "its box is not inside the frame";
  if (!(face.confidence >= kMinConfidence && face.confidence <= 1.0) ||
      face.confidence != recorded_confidence(face.confidence)) {
    return "its confidence is not a recorded one";
  }
  if (!std::all_of(face.landmarks.begin(), face.landmarks.end(), [](const FacePoint& point) {
        return std::isfinite(point.x) && std::isfinite(point.y);
      })) {
    return "its points are not numbers";
  }
  if (!is_unit_vector(face.matcher_vector)) return "its matcher vector is not a unit vector";
  if (face.snapshot_jpeg.empty() || face.snapshot_jpeg.size() > kMaxSnapshotBytes) {
    return "its picture is missing or too large";
  }
  return nullptr;
}

}  // namespace

void require_well_formed(const FaceSampleOutcome& sample, const FrameSize& face_frame) {
  const auto fail = [&](const std::string& what) {
    throw FaceCaptureError("the face sample at " + std::to_string(sample.timestamp_us) +
                           " us is malformed: " + what);
  };
  if (sample.faces.size() > kMaxDetectionsPerFrame) fail("it has too many faces");
  for (std::size_t index = 0; index < sample.faces.size(); ++index) {
    const FaceObservation& face = sample.faces[index];
    if (const char* problem = problem_of(face, face_frame)) {
      fail("face " + std::to_string(index) + ": " + problem);
    }
    if (index > 0 && face.confidence > sample.faces[index - 1].confidence) {
      fail("its faces are not in order");
    }
  }
}

}  // namespace svp::vision::face_capture
