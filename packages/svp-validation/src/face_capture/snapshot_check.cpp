#include "face_capture/snapshot_check.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;

void finding(const FaceCheck& check, const SnapshotRecord& snapshot, std::string cause) {
  check.record(kCodeFaceSnapshotPayload, policy::kFaceSnapshotsEntry, snapshot.line,
               std::move(cause), snapshot.id);
}

// The detections the policy keeps a picture of, in rank order: the most
// confident, and the earlier one of two that are equal. Confidence is the
// recorded value, so the order can be read from the package.
std::vector<const DetectionRecord*> pictured_detections(const AppearanceRecord& appearance) {
  std::vector<const DetectionRecord*> ranked;
  ranked.reserve(appearance.detections.size());
  for (const DetectionRecord& detection : appearance.detections) ranked.push_back(&detection);
  std::ranges::stable_sort(ranked, [](const DetectionRecord* left, const DetectionRecord* right) {
    if (left->confidence != right->confidence) return left->confidence > right->confidence;
    return left->sample_time_us < right->sample_time_us;
  });
  if (ranked.size() > policy::kSnapshotsPerAppearance) {
    ranked.resize(policy::kSnapshotsPerAppearance);
  }
  return ranked;
}

void check_selection(const FaceCheck& check, const AppearanceRecord& appearance) {
  if (appearance.unreadable_detections > 0 || appearance.unreadable_snapshots > 0) return;
  const auto expected = pictured_detections(appearance);
  if (appearance.snapshots.size() != expected.size()) {
    check.record(kCodeFaceSnapshotPayload, policy::kFaceAppearancesEntry, appearance.line,
                 "face appearance does not have the number of snapshots the policy keeps",
                 appearance.id);
  }
  const std::size_t shared = std::min(appearance.snapshots.size(), expected.size());
  for (std::size_t position = 0; position < shared; ++position) {
    if (appearance.snapshots[position].detection_id != expected[position]->id) {
      finding(check, appearance.snapshots[position],
              "snapshot is not of the detection the policy selects for its rank");
    }
  }
}

void check_snapshot(const FaceCheck& check, const AppearanceRecord& appearance,
                    std::size_t position, const policy::FaceCaptureParameters* parameters) {
  const SnapshotRecord& snapshot = appearance.snapshots[position];
  // An unreadable record before this one shifts its position, not its rank.
  if (appearance.unreadable_snapshots == 0) {
    if (std::cmp_not_equal(snapshot.rank, position + 1)) {
      finding(check, snapshot, "snapshot's rank is not its place among its appearance's snapshots");
    }
    if (snapshot.path != policy::face_snapshot_entry(appearance.number, position + 1)) {
      finding(check, snapshot, "snapshot's path is not the one its ID gives");
    }
  }
  if (snapshot.width != policy::kSnapshotEdgePx || snapshot.height != policy::kSnapshotEdgePx) {
    finding(check, snapshot, "snapshot does not have the policy's size");
  }
  const auto detection =
      std::ranges::find(appearance.detections, snapshot.detection_id, &DetectionRecord::id);
  if (detection == appearance.detections.end()) {
    if (appearance.unreadable_detections == 0) {
      finding(check, snapshot, "snapshot names no detection of its appearance");
    }
    return;
  }
  if (parameters != nullptr && has_area(detection->box_norm) &&
      !matches_snapshot_square(snapshot.crop_box_norm, detection->box_norm,
                               parameters->face_frame)) {
    finding(check, snapshot, "snapshot's crop_box_norm is not the square around its detection");
  }
}

}  // namespace

void check_snapshots(const FaceCheck& check, std::span<const AppearanceRecord> appearances,
                     const policy::FaceCaptureParameters* parameters) {
  for (const AppearanceRecord& appearance : appearances) {
    check_selection(check, appearance);
    // Pictures beyond what the policy keeps are reported by their number
    // alone. That bounds the search for each picture's detection.
    const std::size_t checked =
        std::min(appearance.snapshots.size(), policy::kSnapshotsPerAppearance);
    for (std::size_t position = 0; position < checked; ++position) {
      check_snapshot(check, appearance, position, parameters);
    }
  }
}

}  // namespace svp::validation::face_capture
