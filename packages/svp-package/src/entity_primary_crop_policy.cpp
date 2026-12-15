// Owned by Wave 2 area C (entity primary crops).
#include "svp/package/entity_primary_crop_policy.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <algorithm>
#include <map>
#include <unordered_map>
#include <utility>

namespace svp::package {
namespace {

constexpr std::string_view kSpatialRegionKind = "spatial_region";
constexpr std::string_view kTextRegionKind = "text_region";
constexpr std::string_view kFaceDetectionKind = "face_detection";
// The tracker samples each window on its quality's uniform cadence
// (visual_entity_sampling.hpp); a region's frame time is the requested tick.
constexpr std::string_view kTrackerSamplingPolicyId = "visual_entity_window_sampling_v1";
// OCR seeks each sample time it planned (ocr_generation); a text region's
// frame time is that requested seek.
constexpr std::string_view kOcrSamplingPolicyId = "ocr_frame_sampling_v1";

constexpr std::size_t kBoxCoordinateCount = 4;

struct Frame {
  std::int64_t pts_us = 0;
  std::int64_t width = 0;
  std::int64_t height = 0;
};

std::optional<std::string> string_field(const nlohmann::json& record, const char* key) {
  const auto found = record.find(key);
  if (found == record.end() || !found->is_string()) return std::nullopt;
  return found->get<std::string>();
}

std::optional<std::int64_t> integer_field(const nlohmann::json& record, const char* key) {
  const auto found = record.find(key);
  if (found == record.end() || !found->is_number_integer()) return std::nullopt;
  return found->get<std::int64_t>();
}

std::string required_id(const nlohmann::json& record, const char* key, std::string_view layer) {
  std::optional<std::string> id;
  if (record.is_object()) id = string_field(record, key);
  if (!id.has_value() || id->empty()) {
    throw EntityPrimaryCropEvidenceError(std::string(layer) + " has a record without its " + key);
  }
  return *id;
}

// The record's four integer box coordinates, read as [x0, y0, x1, y1].
EntityCropBox box_field(const nlohmann::json& record, const char* key, const std::string& id) {
  const auto found = record.find(key);
  if (found == record.end() || !found->is_array() || found->size() != kBoxCoordinateCount ||
      !std::all_of(found->begin(), found->end(),
                   [](const nlohmann::json& value) { return value.is_number_integer(); })) {
    throw EntityPrimaryCropEvidenceError(id + " has no integer " + key);
  }
  return {.x0 = (*found)[0].get<std::int64_t>(),
          .y0 = (*found)[1].get<std::int64_t>(),
          .x1 = (*found)[2].get<std::int64_t>(),
          .y1 = (*found)[3].get<std::int64_t>()};
}

// Frames with an analysis raster, by ID. A frame record without one cannot
// hold a candidate.
std::unordered_map<std::string, Frame> index_frames(std::span<const nlohmann::json> frames) {
  std::unordered_map<std::string, Frame> indexed;
  for (const auto& record : frames) {
    const std::string id = required_id(record, "id", kFramesEntry);
    const auto pts = integer_field(record, "pts_us");
    const auto width = integer_field(record, "analysis_width");
    const auto height = integer_field(record, "analysis_height");
    if (!pts.has_value() || !width.has_value() || !height.has_value() || *width <= 0 ||
        *height <= 0) {
      continue;
    }
    indexed.try_emplace(id, Frame{.pts_us = *pts, .width = *width, .height = *height});
  }
  return indexed;
}

// The candidate on `frame_ref` with `box` clamped to its raster, or nullopt
// when the frame is not a canonical analysis frame or the clamped box is
// empty (RC2 §16.2.7 items 2 and 3).
std::optional<EntityCropCandidate> eligible(EntityCropEvidenceKind kind, std::string evidence_ref,
                                            const std::string& frame_ref, EntityCropBox box,
                                            const std::unordered_map<std::string, Frame>& frames) {
  const auto frame = frames.find(frame_ref);
  if (frame == frames.end()) return std::nullopt;
  box.x0 = std::max<std::int64_t>(box.x0, 0);
  box.y0 = std::max<std::int64_t>(box.y0, 0);
  box.x1 = std::min(box.x1, frame->second.width);
  box.y1 = std::min(box.y1, frame->second.height);
  if (box.x1 <= box.x0 || box.y1 <= box.y0) return std::nullopt;
  return EntityCropCandidate{.kind = kind,
                             .evidence_ref = std::move(evidence_ref),
                             .frame_ref = frame_ref,
                             .frame_pts_us = frame->second.pts_us,
                             .raster_width = frame->second.width,
                             .raster_height = frame->second.height,
                             .box = box};
}

// Largest area, then earliest frame time, then smallest evidence ID.
bool better(const EntityCropCandidate& left, const EntityCropCandidate& right) {
  if (left.box.area() != right.box.area()) return left.box.area() > right.box.area();
  if (left.frame_pts_us != right.frame_pts_us) return left.frame_pts_us < right.frame_pts_us;
  return left.evidence_ref < right.evidence_ref;
}

void keep_best(std::optional<EntityCropCandidate>& best,
               std::optional<EntityCropCandidate> candidate) {
  if (candidate.has_value() && (!best.has_value() || better(*candidate, *best))) {
    best = std::move(candidate);
  }
}

// The frame of each text region: the earliest pts_us among the
// source_frame_ids of the region's observations, ties to the smallest ID.
// Only frames that are canonical analysis frames count.
std::unordered_map<std::string, std::string> text_region_frames(
    std::span<const nlohmann::json> observations,
    const std::unordered_map<std::string, Frame>& frames) {
  std::unordered_map<std::string, std::pair<std::int64_t, std::string>> earliest;
  for (const auto& record : observations) {
    const std::string observation =
        required_id(record, "text_observation_id", kTextObservationsEntry);
    const auto region = string_field(record, "text_region_id");
    const auto frame_ids = record.find("source_frame_ids");
    if (!region.has_value() || frame_ids == record.end() || !frame_ids->is_array()) continue;
    for (const auto& frame_id : *frame_ids) {
      if (!frame_id.is_string()) {
        throw EntityPrimaryCropEvidenceError(observation + " has a source frame that is not an ID");
      }
      const std::string id = frame_id.get<std::string>();
      const auto frame = frames.find(id);
      if (frame == frames.end()) continue;
      const std::pair<std::int64_t, std::string> key{frame->second.pts_us, id};
      const auto [current, inserted] = earliest.try_emplace(*region, key);
      if (!inserted && key < current->second) current->second = key;
    }
  }
  std::unordered_map<std::string, std::string> selected;
  for (auto& [region, frame] : earliest) selected.emplace(region, std::move(frame.second));
  return selected;
}

// The text region IDs an OCR-derived entity's evidence names.
std::vector<std::string> referenced_text_regions(const nlohmann::json& entity,
                                                 const std::string& entity_id) {
  const auto evidence = entity.find("evidence");
  if (evidence == entity.end() || !evidence->is_object() ||
      string_field(*evidence, "evidence_type") != kOcrTextRegionEvidenceType) {
    return {};
  }
  const auto ids = evidence->find("region_ids");
  if (ids == evidence->end() || !ids->is_array()) {
    throw EntityPrimaryCropEvidenceError(entity_id + " names no text region_ids");
  }
  std::vector<std::string> regions;
  for (const auto& id : *ids) {
    if (!id.is_string()) {
      throw EntityPrimaryCropEvidenceError(entity_id + " has a text region ID that is not text");
    }
    regions.push_back(id.get<std::string>());
  }
  return regions;
}

// The entity each face appearance declares, by appearance ID.
std::unordered_map<std::string, std::string> face_entities(
    std::span<const nlohmann::json> appearances) {
  std::unordered_map<std::string, std::string> entities;
  for (const auto& record : appearances) {
    const std::string id =
        required_id(record, "id", svp::vision::face_capture::kFaceAppearancesEntry);
    if (const auto entity = string_field(record, "entity_id")) entities.try_emplace(id, *entity);
  }
  return entities;
}

}  // namespace

std::string_view entity_crop_evidence_kind_name(EntityCropEvidenceKind kind) {
  switch (kind) {
    case EntityCropEvidenceKind::spatial_region:
      return kSpatialRegionKind;
    case EntityCropEvidenceKind::text_region:
      return kTextRegionKind;
    case EntityCropEvidenceKind::face_detection:
      return kFaceDetectionKind;
  }
  throw std::logic_error("unknown entity crop evidence kind");
}

std::string_view entity_crop_sampling_policy_id(EntityCropEvidenceKind kind) {
  switch (kind) {
    case EntityCropEvidenceKind::spatial_region:
      return kTrackerSamplingPolicyId;
    case EntityCropEvidenceKind::text_region:
      return kOcrSamplingPolicyId;
    case EntityCropEvidenceKind::face_detection:
      return svp::vision::face_capture::kFaceCapturePolicyId;
  }
  throw std::logic_error("unknown entity crop evidence kind");
}

std::vector<EntityPrimaryCrop> select_entity_primary_crops(
    const EntityPrimaryCropEvidence& evidence) {
  const auto frames = index_frames(evidence.frames);

  // Best box candidate per entity, in one pass over the regions and one over
  // the face detections.
  std::unordered_map<std::string, std::optional<EntityCropCandidate>> best_box;
  for (const auto& record : evidence.spatial_regions) {
    const std::string id = required_id(record, "id", kSpatialRegionsEntry);
    const auto entity = string_field(record, "entity_id");
    const auto frame = string_field(record, "frame_id");
    if (!entity.has_value() || !frame.has_value()) continue;
    keep_best(best_box[*entity],
              eligible(EntityCropEvidenceKind::spatial_region, id, *frame,
                       box_field(record, "box_px", id), frames));
  }
  const auto face_entity = face_entities(evidence.face_appearances);
  for (const auto& record : evidence.face_detections) {
    const std::string id =
        required_id(record, "id", svp::vision::face_capture::kFaceDetectionsEntry);
    const auto appearance = string_field(record, "appearance_id");
    const auto frame = string_field(record, "frame_id");
    if (!appearance.has_value() || !frame.has_value()) continue;
    const auto entity = face_entity.find(*appearance);
    if (entity == face_entity.end()) continue;
    keep_best(best_box[entity->second],
              eligible(EntityCropEvidenceKind::face_detection, id, *frame,
                       box_field(record, "box_px", id), frames));
  }

  std::unordered_map<std::string, const nlohmann::json*> text_regions;
  for (const auto& record : evidence.text_regions) {
    text_regions.try_emplace(required_id(record, "text_region_id", kTextRegionsEntry),
                             &record);
  }
  const auto region_frames = text_region_frames(evidence.text_observations, frames);

  std::vector<EntityPrimaryCrop> crops;
  crops.reserve(evidence.entities.size());
  for (const auto& record : evidence.entities) {
    EntityPrimaryCrop crop{.entity_id = required_id(record, "id", kEntitiesEntry)};
    if (const auto box = best_box.find(crop.entity_id); box != best_box.end()) {
      crop.winner = box->second;
    }
    for (const std::string& region_id : referenced_text_regions(record, crop.entity_id)) {
      const auto region = text_regions.find(region_id);
      const auto frame = region_frames.find(region_id);
      if (region == text_regions.end() || frame == region_frames.end()) continue;
      keep_best(crop.winner, eligible(EntityCropEvidenceKind::text_region, region_id,
                                      frame->second,
                                      box_field(*region->second, "bbox_px", region_id), frames));
    }
    crops.push_back(std::move(crop));
  }
  return crops;
}

nlohmann::json::object_t entity_primary_crop_locators(const EntityCropCandidate& winner) {
  return {{"source_evidence_kind", std::string(entity_crop_evidence_kind_name(winner.kind))},
          {"source_evidence_ref", winner.evidence_ref},
          {"crop_box_px", {winner.box.x0, winner.box.y0, winner.box.x1, winner.box.y1}},
          {"sampling_policy_id", std::string(entity_crop_sampling_policy_id(winner.kind))}};
}

}  // namespace svp::package
