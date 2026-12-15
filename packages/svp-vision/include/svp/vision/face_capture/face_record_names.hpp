#pragma once

// Entry names and IDs of the face appearance layer (RC2 §13.5.1, §18.4).
// Appearance, entity and track share one number, counted from 1.

#include <cstddef>
#include <string>
#include <string_view>

namespace svp::vision::face_capture {

inline constexpr std::string_view kFaceAppearancesEntry = "entities/face_appearances.jsonl";
inline constexpr std::string_view kFaceDetectionsEntry = "entities/face_detections.jsonl";
inline constexpr std::string_view kFaceSnapshotsEntry = "entities/face_snapshots.jsonl";
// Every snapshot file is in this folder.
inline constexpr std::string_view kFaceSnapshotFolder = "entities/face_snapshots/";
inline constexpr std::string_view kFaceSnapshotMediaType = "image/jpeg";
inline constexpr std::string_view kFaceCaptureRecordEntry = "provenance/face_capture.json";
inline constexpr std::string_view kFaceCaptureSchemaVersion = "svp-face-capture-1";
inline constexpr std::string_view kFaceCaptureProcessorId = "proc_face_capture_0001";

// face_capture.json states and the one reason an uncovered span has.
inline constexpr std::string_view kFaceCaptureDisabled = "disabled";
inline constexpr std::string_view kFaceCaptureCompleted = "completed";
inline constexpr std::string_view kFaceCapturePartial = "partial";
inline constexpr std::string_view kFaceUncoveredFrameDecode = "frame_decode";

// A face entity's entity_type, and the evidence_kind its track declares.
inline constexpr std::string_view kFaceEntityType = "face_region";
inline constexpr std::string_view kFaceTrackEvidenceKind = "face_detection";

[[nodiscard]] std::string face_appearance_id(std::size_t number);
[[nodiscard]] std::string face_entity_id(std::size_t number);
[[nodiscard]] std::string face_track_id(std::size_t number);
// `position` counts the appearance's detections from 1.
[[nodiscard]] std::string face_detection_id(std::size_t number, std::size_t position);
// `rank` counts from 1.
[[nodiscard]] std::string face_snapshot_id(std::size_t number, std::size_t rank);
[[nodiscard]] std::string face_snapshot_entry(std::size_t number, std::size_t rank);

}  // namespace svp::vision::face_capture
