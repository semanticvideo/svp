#pragma once

// Which faces of one sample are the faces of the sample before it (RC2
// §13.5.2 Linking). The caller makes sure that the samples are neighbors in
// one shot.

#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace svp::vision::face_capture {

// For each face of `later`, the position in `earlier` of the face it
// continues, or nullopt. No face of `earlier` is continued twice.
//
// "Best overlap" and "runner-up" mean every face of the other sample, not
// only those that could link. A face that overlaps almost as much but is too
// large, too small, or looks different still makes it doubtful which face
// moved where, and a doubtful case must become two appearances. For the same
// reason the second-best overlap never links in place of a best one that may
// not.
[[nodiscard]] std::vector<std::optional<std::size_t>> link_faces(
    std::span<const FaceObservation> earlier, std::span<const FaceObservation> later);

}  // namespace svp::vision::face_capture
