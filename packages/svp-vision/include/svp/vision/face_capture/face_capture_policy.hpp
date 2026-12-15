#pragma once

// The `face_capture_v1` policy (RC2 §13.5.2): every value that decides which
// faces a package holds. The builder and the validator both read it from
// here. A changed value needs a new policy ID.

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace svp::vision::face_capture {

inline constexpr std::string_view kFaceCapturePolicyId = "face_capture_v1";

// Faces are looked for at most this far apart, in frames the visual tracker
// already samples (face_sampling.hpp).
inline constexpr std::int64_t kMaxSampleIntervalUs = 666'666;
// The face frame is shrunk to this long edge to find faces, never enlarged.
inline constexpr int kDetectionLongEdgePx = 1280;
// Below this, detections are mostly hands, objects, and blurred faces.
inline constexpr double kMinConfidence = 0.8;
// Source display pixels of the box inside the frame.
inline constexpr double kMinFaceHeightPx = 40.0;
inline constexpr std::size_t kMaxDetectionsPerFrame = 64;
// Two detections that overlap more than this are one face.
inline constexpr double kDuplicateIou = 0.3;
inline constexpr double kMinLinkIou = 0.3;
inline constexpr double kMaxLinkScale = 1.6;
inline constexpr double kMinLinkMargin = 0.15;
// Cosine similarity of the matcher's vectors.
inline constexpr double kMinLinkSimilarity = 0.4;
inline constexpr std::size_t kSnapshotsPerAppearance = 3;
inline constexpr int kSnapshotEdgePx = 256;
// On each side, as a fraction of the longer side of the box.
inline constexpr double kSnapshotMargin = 0.25;
inline constexpr std::size_t kMaxSnapshotBytes = 65'536;
// The face frame is the source's displayed frame, reduced to this long edge
// when it is longer (4K UHD): more pixels would not fit the 256-pixel
// picture of any but a frame-filling face, and they bound one frame's memory.
inline constexpr int kFaceFrameLongEdgePx = 3840;

// The policy's table in RC2 §13.5.2 by parameter name, as the face capture
// processor record states it.
[[nodiscard]] nlohmann::json face_capture_policy_values();

}  // namespace svp::vision::face_capture
