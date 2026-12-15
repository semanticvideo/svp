#include "face_linking.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <algorithm>

namespace svp::vision::face_capture {
namespace {

// The largest overlap of one face with the faces of the other sample.
struct BestOverlap {
  std::size_t partner = 0;
  double best = 0.0;
  double runner_up = 0.0;

  void consider(std::size_t candidate, double overlap) {
    if (overlap > best) {
      runner_up = best;
      best = overlap;
      partner = candidate;
    } else {
      runner_up = std::max(runner_up, overlap);
    }
  }

  // Whether the best overlap is enough and is no close call.
  [[nodiscard]] bool clear() const {
    return best >= kMinLinkIou && best - runner_up >= kMinLinkMargin;
  }
};

bool sizes_agree(const FaceBox& left, const FaceBox& right) {
  const double left_height = left.height();
  const double right_height = right.height();
  return std::max(left_height, right_height) <=
         std::min(left_height, right_height) * kMaxLinkScale;
}

bool looks_agree(const FaceObservation& left, const FaceObservation& right) {
  double cosine = 0.0;
  for (std::size_t index = 0; index < kMatcherVectorLength; ++index) {
    cosine += static_cast<double>(left.matcher_vector[index]) * right.matcher_vector[index];
  }
  return cosine >= kMinLinkSimilarity;
}

}  // namespace

std::vector<std::optional<std::size_t>> link_faces(std::span<const FaceObservation> earlier,
                                                   std::span<const FaceObservation> later) {
  std::vector<BestOverlap> from_earlier(earlier.size());
  std::vector<BestOverlap> from_later(later.size());
  for (std::size_t old_face = 0; old_face < earlier.size(); ++old_face) {
    for (std::size_t new_face = 0; new_face < later.size(); ++new_face) {
      const double overlap = box_iou(earlier[old_face].box, later[new_face].box);
      from_earlier[old_face].consider(new_face, overlap);
      from_later[new_face].consider(old_face, overlap);
    }
  }
  std::vector<std::optional<std::size_t>> links(later.size());
  for (std::size_t new_face = 0; new_face < later.size(); ++new_face) {
    if (!from_later[new_face].clear()) continue;
    const std::size_t old_face = from_later[new_face].partner;
    if (!from_earlier[old_face].clear() || from_earlier[old_face].partner != new_face) continue;
    if (sizes_agree(earlier[old_face].box, later[new_face].box) &&
        looks_agree(earlier[old_face], later[new_face])) {
      links[new_face] = old_face;
    }
  }
  return links;
}

}  // namespace svp::vision::face_capture
