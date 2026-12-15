#include "svp/vision/face_capture/face_capture_policy.hpp"

namespace svp::vision::face_capture {

nlohmann::json face_capture_policy_values() {
  return {{"max_sample_interval_us", kMaxSampleIntervalUs},
          {"detection_long_edge_px", kDetectionLongEdgePx},
          {"min_confidence", kMinConfidence},
          {"min_face_height_px", kMinFaceHeightPx},
          {"max_detections_per_frame", kMaxDetectionsPerFrame},
          {"duplicate_iou", kDuplicateIou},
          {"min_link_iou", kMinLinkIou},
          {"max_link_scale", kMaxLinkScale},
          {"min_link_margin", kMinLinkMargin},
          {"min_link_similarity", kMinLinkSimilarity},
          {"snapshots_per_appearance", kSnapshotsPerAppearance},
          {"snapshot_edge_px", kSnapshotEdgePx},
          {"snapshot_margin", kSnapshotMargin},
          {"max_snapshot_bytes", kMaxSnapshotBytes}};
}

}  // namespace svp::vision::face_capture
