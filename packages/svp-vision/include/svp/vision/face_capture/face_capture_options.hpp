#pragma once

// What a tracking run needs to capture faces besides its own options. Absent
// means face capture is off, which is the default (RC2 §13.5).

#include "svp/vision/face_capture/face_appearance_builder.hpp"
#include "svp/vision/face_capture/face_models.hpp"

#include <vector>

namespace svp::vision::face_capture {

struct FaceCaptureOptions {
  FaceModelOptions models;
  // The package's shots. Only the reduction reads them: a window's outcome
  // does not depend on them.
  std::vector<FaceShot> shots;
};

}  // namespace svp::vision::face_capture
