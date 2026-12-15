#include "face_capture/appearance_check.hpp"

#include "svp/vision/face_capture/face_record_names.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <utility>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;

struct ShotInterval {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

// What appearances are numbered by (RC2 §13.5.1 rule 2), as far as the
// package holds it: the detector's output order, which settles the rest, is
// not recorded.
using NumberingKey = std::tuple<std::int64_t, std::int64_t, PixelBox>;

void finding(const FaceCheck& check, const AppearanceRecord& appearance, std::string cause) {
  check.record(kCodeFaceAppearanceRecord, policy::kFaceAppearancesEntry, appearance.line,
               std::move(cause), appearance.id);
}

std::optional<ShotInterval> shot_of(const FaceCheck& check, const AppearanceRecord& appearance) {
  const auto* shot = check.layers.layer(kShotsEntry, "id").find(appearance.shot_id);
  if (shot == nullptr) return std::nullopt;
  const auto start_us = json_integer_field(shot->value, "start_us");
  const auto end_us = json_integer_field(shot->value, "end_us");
  if (!start_us || !end_us) return std::nullopt;
  return ShotInterval{.start_us = *start_us, .end_us = *end_us};
}

void check_identity(const FaceCheck& check, const AppearanceRecord& appearance) {
  if (appearance.id != policy::face_appearance_id(appearance.number)) {
    finding(check, appearance, "face appearances are not numbered from 1 in file order");
  }
  if (appearance.entity_id != policy::face_entity_id(appearance.number) ||
      appearance.track_id != policy::face_track_id(appearance.number)) {
    finding(check, appearance, "face appearance's entity and track do not have its number");
  }
  if (appearance.processor_id != policy::kFaceCaptureProcessorId) {
    finding(check, appearance, "face appearance does not name the face capture processor");
  }
}

void check_detections_listed(const FaceCheck& check, const AppearanceRecord& appearance) {
  if (std::cmp_not_equal(appearance.detection_count,
                         appearance.detections.size() + appearance.unreadable_detections)) {
    finding(check, appearance, "face appearance's detection_count is not its number of detections");
  }
  if (appearance.unreadable_detections > 0 || appearance.detections.empty()) return;
  const DetectionRecord& first = appearance.detections.front();
  const DetectionRecord& last = appearance.detections.back();
  if (appearance.start_us != first.sample_time_us) {
    finding(check, appearance, "face appearance does not start at its first detection");
  }
  if (appearance.start_frame_id != first.frame_id || appearance.end_frame_id != last.frame_id) {
    finding(check, appearance,
            "face appearance's frames are not those of its first and last detection");
  }
}

void check_snapshots_listed(const FaceCheck& check, const AppearanceRecord& appearance) {
  if (appearance.unreadable_snapshots > 0) return;
  if (!std::ranges::equal(appearance.snapshot_ids, appearance.snapshots, {}, {},
                          &SnapshotRecord::id)) {
    finding(check, appearance, "face appearance's snapshot_ids are not its snapshots in rank order");
  }
}

void check_shot(const FaceCheck& check, const AppearanceRecord& appearance,
                const std::optional<ShotInterval>& shot,
                const policy::FaceCaptureParameters* parameters) {
  if (!shot.has_value()) {
    finding(check, appearance, "face appearance names no shot with an interval");
    return;
  }
  const auto inside = [&](const DetectionRecord& detection) {
    return detection.sample_time_us >= shot->start_us && detection.sample_time_us < shot->end_us;
  };
  if (!std::ranges::all_of(appearance.detections, inside)) {
    finding(check, appearance, "face appearance has a detection outside its shot");
  }
  if (parameters == nullptr || appearance.unreadable_detections > 0 ||
      appearance.detections.empty()) {
    return;
  }
  const std::int64_t last_us = appearance.detections.back().sample_time_us;
  // A time off the plan is reported with its detection; adding to it could
  // overflow.
  if (!policy::find_face_sample(parameters->sampling, last_us)) return;
  if (appearance.end_us !=
      std::min(last_us + parameters->sampling.sample_interval_us, shot->end_us)) {
    finding(check, appearance,
            "face appearance does not end one sample interval after its last detection, or with "
            "its shot");
  }
}

}  // namespace

void check_appearances(const FaceCheck& check, std::span<const AppearanceRecord> appearances,
                       const policy::FaceCaptureParameters* parameters) {
  std::optional<NumberingKey> previous;
  for (const AppearanceRecord& appearance : appearances) {
    const auto shot = shot_of(check, appearance);
    check_identity(check, appearance);
    check_detections_listed(check, appearance);
    check_snapshots_listed(check, appearance);
    check_shot(check, appearance, shot, parameters);

    if (!shot.has_value() || appearance.detections.empty()) continue;
    NumberingKey key{shot->start_us, appearance.start_us, appearance.detections.front().box_px};
    if (previous.has_value() && key < *previous) {
      finding(check, appearance,
              "face appearances are not numbered by shot, start and first detected box");
    }
    previous = std::move(key);
  }
}

}  // namespace svp::validation::face_capture
