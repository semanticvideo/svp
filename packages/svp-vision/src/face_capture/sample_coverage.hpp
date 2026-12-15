#pragma once

#include "svp/vision/face_capture/face_appearance_builder.hpp"

#include <cstddef>
#include <vector>

namespace svp::vision::face_capture {

// Which planned samples were examined, and what that leaves uncovered.
class SampleCoverage {
 public:
  // Both must outlive this. A sample is marked with its position in
  // plan.samples and the position of its shot.
  SampleCoverage(const FaceSamplingPlan& plan, const std::vector<FaceShot>& shots);

  void mark_examined(std::size_t sample, std::size_t shot);

  // Fills the sample and shot counts and the uncovered spans.
  void describe(FaceCaptureResult& result) const;

 private:
  const FaceSamplingPlan& plan_;
  std::vector<bool> sample_examined_;
  std::vector<bool> shot_examined_;
};

}  // namespace svp::vision::face_capture
