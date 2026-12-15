// Owned by Wave 2 area C (entity primary crops).
#include "entity_crop_embedding_validation.hpp"

#include "embedding_processor_records.hpp"
#include "svp/package/embedding_processor_ids.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;
using svp::package::EntityCropCandidate;

using svp::package::kEntitiesEntry;
using svp::package::kFramesEntry;
using svp::package::kSpatialRegionsEntry;
using svp::package::kTextObservationsEntry;
using svp::package::kTextRegionsEntry;
using svp::vision::face_capture::kFaceAppearancesEntry;
using svp::vision::face_capture::kFaceDetectionsEntry;

// The record values of an optional evidence layer; nullopt with `cause` set
// when it exists but cannot be read. An absent layer holds no evidence.
std::optional<std::vector<nlohmann::json>> evidence_records(EmbeddingSourceLayers& layers,
                                                            std::string_view entry,
                                                            std::string_view id_field,
                                                            std::optional<std::string>& cause) {
  const auto& layer = layers.layer(entry, id_field);
  if (layer.present && !layer.readable()) {
    cause = std::string{entry} + " is not readable";
    return std::nullopt;
  }
  std::vector<nlohmann::json> values;
  values.reserve(layer.records.size());
  for (const auto& record : layer.records) values.push_back(record.value);
  return values;
}

// Each entity's winner under the shared policy, from the packaged evidence;
// nullopt with `cause` set when the evidence cannot be read.
std::optional<std::map<std::string, std::optional<EntityCropCandidate>>> replay_winners(
    EmbeddingSourceLayers& layers, std::optional<std::string>& cause) {
  auto entities = evidence_records(layers, kEntitiesEntry, "id", cause);
  auto regions = evidence_records(layers, kSpatialRegionsEntry, "id", cause);
  auto text_regions = evidence_records(layers, kTextRegionsEntry, "text_region_id", cause);
  auto observations =
      evidence_records(layers, kTextObservationsEntry, "text_observation_id", cause);
  auto frames = evidence_records(layers, kFramesEntry, "id", cause);
  auto face_appearances = evidence_records(layers, kFaceAppearancesEntry, "id", cause);
  auto face_detections = evidence_records(layers, kFaceDetectionsEntry, "id", cause);
  if (cause.has_value()) return std::nullopt;
  try {
    std::map<std::string, std::optional<EntityCropCandidate>> winners;
    for (auto& crop : svp::package::select_entity_primary_crops({.entities = *entities,
                                                                 .spatial_regions = *regions,
                                                                 .text_regions = *text_regions,
                                                                 .text_observations = *observations,
                                                                 .frames = *frames,
                                                                 .face_appearances =
                                                                     *face_appearances,
                                                                 .face_detections =
                                                                     *face_detections})) {
      winners.emplace(std::move(crop.entity_id), std::move(crop.winner));
    }
    return winners;
  } catch (const svp::package::EntityPrimaryCropEvidenceError& error) {
    cause = std::string("entity crop evidence is malformed: ") + error.what();
    return std::nullopt;
  }
}

// One expected crop per retained entity (RC2 §16.2.7 item 7). Evidence the
// policy cannot read leaves coverage unestablished.
ExpectedEmbeddingSources entity_sources(EmbeddingCoverageContext& context) {
  std::optional<std::string> cause;
  if (required_source_layer(context, kEntitiesEntry, "id", cause) == nullptr ||
      !replay_winners(context.layers, cause).has_value()) {
    return unestablished_embedding_sources(*cause);
  }
  return every_source_record(context, kEntitiesEntry, EmbeddingInputKind::entity_primary_crop);
}

// The crop's frame and source evidence resolve to their layers.
void check_row(const EmbeddingRowCheck& check) {
  const auto& row = check.row;
  const auto frame_ref = json_string_field(row.value, "source_frame_ref");
  if (!frame_ref.has_value() ||
      check.layers.layer(kFramesEntry, "id").find(*frame_ref) == nullptr) {
    check.reference.unresolved("entity_primary_crop source_frame_ref names no frame");
  }
  const auto evidence_kind = json_string_field(row.value, "source_evidence_kind");
  const auto evidence_ref = json_string_field(row.value, "source_evidence_ref");
  if (!evidence_ref.has_value()) {
    return;
  }
  if (evidence_kind == "spatial_region") {
    const auto* region = check.layers.layer(kSpatialRegionsEntry, "id").find(*evidence_ref);
    if (region == nullptr || json_string_field(region->value, "entity_id") != row.input_ref ||
        json_string_field(region->value, "frame_id") != frame_ref) {
      check.reference.unresolved(
          "entity_primary_crop spatial evidence names no region of the entity on its frame");
    }
  } else if (evidence_kind == "text_region") {
    if (check.layers.layer(kTextRegionsEntry, "text_region_id").find(*evidence_ref) == nullptr) {
      check.reference.unresolved("entity_primary_crop text evidence names no text region");
    }
  } else if (evidence_kind == "face_detection") {
    const auto* detection = check.layers.layer(kFaceDetectionsEntry, "id").find(*evidence_ref);
    const auto* appearance =
        detection == nullptr
            ? nullptr
            : check.layers.layer(kFaceAppearancesEntry, "id")
                  .find(json_string_field(detection->value, "appearance_id").value_or(""));
    if (appearance == nullptr ||
        json_string_field(appearance->value, "entity_id") != row.input_ref ||
        json_string_field(detection->value, "frame_id") != frame_ref) {
      check.reference.unresolved(
          "entity_primary_crop face evidence names no face detection of the entity on its frame");
    }
  }
}

// Every crop row's winner and bounds replay from the packaged evidence
// (RC2 §23.6 rule 5): the evidence and frame are the policy's winner, and
// crop_box_px, sampling_policy_id and sample_time_us are the winner's.
void check_winners(const EmbeddingCategoryCheck& check) {
  if (check.state == EmbeddingCategoryState::omitted_by_request || !check.records.rows_readable) {
    return;
  }
  std::optional<std::map<std::string, std::optional<EntityCropCandidate>>> winners;
  std::optional<std::string> cause;
  EmbeddingFindingAggregator findings;
  for (const auto& row : check.records.rows) {
    if (row.kind != EmbeddingInputKind::entity_primary_crop) continue;
    if (!winners.has_value()) {
      winners = replay_winners(check.layers, cause);
      if (!winners.has_value()) return;  // Coverage reports the unreadable evidence.
    }
    const auto entity = winners->find(row.input_ref);
    if (entity == winners->end()) continue;  // Reference validation reports the orphan.
    const std::string path = record_report_path(kEmbeddingIndexEntry, row.line);
    if (!entity->second.has_value()) {
      findings.add(kCodeEmbeddingUnresolvedReference, path,
                   "entity_primary_crop row exists for an entity with no eligible crop evidence",
                   row.id);
      continue;
    }
    const EntityCropCandidate& winner = *entity->second;
    const auto expected = svp::package::entity_primary_crop_locators(winner);
    const auto field = [&row](const char* key) {
      const auto found = row.value.find(key);
      return found == row.value.end() ? nlohmann::json() : *found;
    };
    if (field("source_evidence_kind") != expected.at("source_evidence_kind") ||
        field("source_evidence_ref") != expected.at("source_evidence_ref") ||
        field("source_frame_ref") != winner.frame_ref) {
      findings.add(kCodeEmbeddingUnresolvedReference, path,
                   "entity_primary_crop evidence is not the crop policy's winner " +
                       expected.at("source_evidence_ref").get<std::string>(),
                   row.id);
    } else if (field("crop_box_px") != expected.at("crop_box_px") ||
               field("sampling_policy_id") != expected.at("sampling_policy_id") ||
               row.sample_time_us != winner.frame_pts_us) {
      findings.add(kCodeEmbeddingRecordInvalid, path,
                   "entity_primary_crop bounds, sampling policy or sample time differ from the "
                   "crop policy's winner",
                   row.id);
    }
  }
  findings.flush(check.report, check.registry);
}

void check_category(const EmbeddingCategoryCheck& check) {
  static constexpr EmbeddingInputKind kKinds[] = {EmbeddingInputKind::entity_primary_crop};
  check_winners(check);
  check_embedding_processor_record(check, svp::package::kEntityPrimaryCropEmbeddingProcessorId,
                                   kKinds);
}

}  // namespace

EmbeddingCategoryValidation entity_crop_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::entity_primary_crop,
          .enumerator = entity_sources,
          .check_row = check_row,
          .check_category = check_category,
          .own_records_entry = {}};
}

}  // namespace svp::validation
