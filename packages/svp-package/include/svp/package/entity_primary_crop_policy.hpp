#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// The entity primary crop policy (RC2 §16.2.7): candidate evidence,
// eligibility, ordering and the one winning crop per retained entity, shared
// by the builder and the validator. It is pure: it reads finalized package
// records and returns the same winners for the same records, whatever their
// order on disk.
//
// Candidates, read after tracker retention and the OCR-derived entity
// fallback:
//   - spatial_region: each spatial/regions.jsonl record whose entity_id is the
//     entity, on its frame_id with its box_px [x0, y0, x1, y1];
//   - text_region: each text region the entity's evidence.region_ids names,
//     on the frame with the earliest canonical PTS among the source_frame_ids
//     of the text observations of that region (ties: smallest frame ID), with
//     its bbox_px [left, top, right, bottom];
//   - face_detection: each entities/face_detections.jsonl record of the face
//     appearance whose entity_id is the entity, on its frame_id with its
//     box_px [x0, y0, x1, y1] (RC2 §13.5).
//
// Bounds are clamped to the frame's analysis raster (analysis_width,
// analysis_height). A candidate is eligible when its frame is a record of
// timeline/frames.jsonl with a positive raster and its clamped box has
// positive area. The winner has the largest clamped area, then the earliest
// frame pts_us, then the smallest evidence ID in byte order.

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace svp::package {

// The evidence_type of an OCR-derived entity's evidence object, whose
// region_ids name the text regions it was built from. entity_writer.cpp
// writes it; the policy reads it.
inline constexpr std::string_view kOcrTextRegionEvidenceType = "ocr_text_region";

// The package entries the policy reads, and the provenance entry whose
// tracker record locates each spatial winner's decode. The builder and the
// validator both read them through these names.
inline constexpr std::string_view kEntitiesEntry = "entities/entities.jsonl";
inline constexpr std::string_view kSpatialRegionsEntry = "spatial/regions.jsonl";
inline constexpr std::string_view kTextRegionsEntry = "text/text_regions.jsonl";
inline constexpr std::string_view kTextObservationsEntry = "text/text_observations.jsonl";
inline constexpr std::string_view kFramesEntry = "timeline/frames.jsonl";
inline constexpr std::string_view kProcessorsEntry = "provenance/processors.jsonl";

// Names the winner rule above in the crop unit's processor record and the
// build's embedding identity. A changed rule takes a new name.
inline constexpr std::string_view kEntityPrimaryCropSelectionPolicyId =
    "largest_clamped_area_earliest_frame_smallest_evidence_id";

enum class EntityCropEvidenceKind { spatial_region, text_region, face_detection };

// The row's source_evidence_kind value.
[[nodiscard]] std::string_view entity_crop_evidence_kind_name(EntityCropEvidenceKind kind);

// The row's sampling_policy_id: names how the evidence frame's sample time
// was chosen, so sample_time_us is read as a requested sampling time and
// never as a source PTS. spatial_region frames are the tracker's uniform
// window cadence; text_region frames are OCR's sample seeks; face_detection
// frames are the window samples face capture owns.
[[nodiscard]] std::string_view entity_crop_sampling_policy_id(EntityCropEvidenceKind kind);

// Half-open pixel bounds [x0, x1) x [y0, y1) on the canonical analysis raster.
struct EntityCropBox {
  std::int64_t x0 = 0;
  std::int64_t y0 = 0;
  std::int64_t x1 = 0;
  std::int64_t y1 = 0;

  [[nodiscard]] std::int64_t area() const noexcept { return (x1 - x0) * (y1 - y0); }
  bool operator==(const EntityCropBox&) const = default;
};

struct EntityCropCandidate {
  EntityCropEvidenceKind kind = EntityCropEvidenceKind::spatial_region;
  std::string evidence_ref;
  std::string frame_ref;
  // The frame record's pts_us: its requested sampling time.
  std::int64_t frame_pts_us = 0;
  // The frame's analysis raster.
  std::int64_t raster_width = 0;
  std::int64_t raster_height = 0;
  // Clamped to the raster.
  EntityCropBox box;

  bool operator==(const EntityCropCandidate&) const = default;
};

struct EntityPrimaryCrop {
  std::string entity_id;
  // Empty when no candidate is eligible: the entity then fails coverage.
  std::optional<EntityCropCandidate> winner;

  bool operator==(const EntityPrimaryCrop&) const = default;
};

// The finalized records the policy reads, each in its file order.
struct EntityPrimaryCropEvidence {
  std::span<const nlohmann::json> entities;           // kEntitiesEntry
  std::span<const nlohmann::json> spatial_regions;    // kSpatialRegionsEntry
  std::span<const nlohmann::json> text_regions;       // kTextRegionsEntry
  std::span<const nlohmann::json> text_observations;  // kTextObservationsEntry
  std::span<const nlohmann::json> frames;             // kFramesEntry
  // Empty in a package without the face appearance layer.
  std::span<const nlohmann::json> face_appearances = {};  // kFaceAppearancesEntry
  std::span<const nlohmann::json> face_detections = {};   // kFaceDetectionsEntry
};

// Evidence that cannot be read as the policy requires: a record without its
// ID, or a box that is not four integers.
class EntityPrimaryCropEvidenceError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// One crop per entity record, in entities file order. Throws
// EntityPrimaryCropEvidenceError for malformed evidence.
[[nodiscard]] std::vector<EntityPrimaryCrop> select_entity_primary_crops(
    const EntityPrimaryCropEvidence& evidence);

// The winner's RC2 §16.2.7 row locators: source_evidence_kind,
// source_evidence_ref, crop_box_px and sampling_policy_id. The builder writes
// them and the validator compares a row's locators with them.
[[nodiscard]] nlohmann::json::object_t entity_primary_crop_locators(
    const EntityCropCandidate& winner);

}  // namespace svp::package
