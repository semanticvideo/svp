#include "face_capture/entity_check.hpp"

#include "face_capture/face_ids.hpp"
#include "svp/package/binary_blocks_manifest.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/package/relationship_type_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;

constexpr std::string_view kRelationshipsEntry = "relationships/relationships.jsonl";

void entity_finding(const FaceCheck& check, std::size_t line, std::string cause,
                    std::string subject) {
  check.record(kCodeFaceAppearanceRecord, svp::package::kEntitiesEntry, line, std::move(cause),
               std::move(subject));
}

void track_finding(const FaceCheck& check, std::size_t line, std::string cause,
                   std::string subject) {
  check.record(kCodeFaceAppearanceRecord, kEntityTracksEntry, line, std::move(cause),
               std::move(subject));
}

bool lists_only(const nlohmann::json& record, const char* key, const std::string& id) {
  const auto found = record.find(key);
  return found != record.end() && found->is_array() && found->size() == 1 &&
         found->front() == id;
}

void check_entity(const FaceCheck& check, const JsonLineRecord& entity,
                  const AppearanceRecord& appearance) {
  if (json_string_field(entity.value, "entity_type") != policy::kFaceEntityType) {
    entity_finding(check, entity.line, "face entity is not a face_region", appearance.entity_id);
  }
  if (!lists_only(entity.value, "track_ids", appearance.track_id)) {
    entity_finding(check, entity.line, "face entity does not list its appearance's track alone",
                   appearance.entity_id);
  }
  if (json_integer_field(entity.value, "first_seen_us") != appearance.start_us ||
      json_integer_field(entity.value, "last_seen_us") != appearance.end_us) {
    entity_finding(check, entity.line, "face entity's times are not its appearance's",
                   appearance.entity_id);
  }
  if (json_string_field(entity.value, "processor_id") != policy::kFaceCaptureProcessorId) {
    entity_finding(check, entity.line, "face entity does not name the face capture processor",
                   appearance.entity_id);
  }
}

void check_track(const FaceCheck& check, const JsonLineRecord& track,
                 const AppearanceRecord& appearance) {
  const auto& value = track.value;
  if (json_string_field(value, "entity_id") != appearance.entity_id) {
    track_finding(check, track.line, "face track does not name its appearance's entity",
                  appearance.track_id);
  }
  if (json_string_field(value, "evidence_kind") != policy::kFaceTrackEvidenceKind ||
      json_integer_field(value, "region_count") != std::int64_t{0}) {
    track_finding(check, track.line,
                  "face track does not declare face detections, and no regions, as its evidence",
                  appearance.track_id);
  }
  if (json_integer_field(value, "face_detection_count") != appearance.detection_count) {
    track_finding(check, track.line, "face track's face_detection_count is not its appearance's",
                  appearance.track_id);
  }
  if (json_integer_field(value, "start_us") != appearance.start_us ||
      json_integer_field(value, "end_us") != appearance.end_us ||
      json_string_field(value, "start_frame_id") != appearance.start_frame_id ||
      json_string_field(value, "end_frame_id") != appearance.end_frame_id) {
    track_finding(check, track.line, "face track's times and frames are not its appearance's",
                  appearance.track_id);
  }
  if (json_string_field(value, "processor_id") != policy::kFaceCaptureProcessorId) {
    track_finding(check, track.line, "face track does not name the face capture processor",
                  appearance.track_id);
  }
}

// What differs between entities and tracks when they are matched with
// appearances.
struct DeclaredKind {
  std::string_view entry;
  std::string_view name;
  std::string AppearanceRecord::*id;
  // The appearance record's field that `id` was read from.
  std::string_view id_field;
  bool (*is_declared)(const nlohmann::json& record);
  void (*check)(const FaceCheck& check, const JsonLineRecord& record,
                const AppearanceRecord& appearance);
};

// Every declared record is claimed by one appearance, and every appearance
// has one record.
void check_declared(const FaceCheck& check, std::span<const AppearanceRecord> appearances,
                    const DeclaredKind& kind) {
  const std::string name{kind.name};
  std::unordered_map<std::string, const AppearanceRecord*> claimed;
  for (const AppearanceRecord& appearance : appearances) {
    if (!claimed.emplace(appearance.*kind.id, &appearance).second) {
      check.record(kCodeFaceAppearanceRecord, policy::kFaceAppearancesEntry, appearance.line,
                   "face appearances share one " + name, appearance.*kind.id);
    }
  }
  // An appearance record that does not fit its schema has its own finding;
  // what it names is not reported as well.
  std::unordered_set<std::string> named;
  for (const auto& record : check.layers.layer(policy::kFaceAppearancesEntry, "id").records) {
    if (auto id = json_string_field(record.value, kind.id_field)) named.insert(std::move(*id));
  }
  auto unmatched = claimed;
  for (const auto& record : check.layers.layer(kind.entry, "id").records) {
    if (!kind.is_declared(record.value)) continue;
    const auto id = json_string_field(record.value, "id").value_or("");
    const auto owner = claimed.find(id);
    if (owner == claimed.end()) {
      if (named.contains(id)) continue;
      check.record(kCodeFaceAppearanceRecord, kind.entry, record.line,
                   "declared " + name + " belongs to no face appearance", id);
      continue;
    }
    if (unmatched.erase(id) == 0) {
      check.record(kCodeFaceAppearanceRecord, kind.entry, record.line,
                   "more than one record declares the same " + name, id);
      continue;
    }
    kind.check(check, record, *owner->second);
  }
  // In file order, so the report does not depend on the map.
  for (const AppearanceRecord& appearance : appearances) {
    const auto missing = unmatched.find(appearance.*kind.id);
    if (missing != unmatched.end() && missing->second == &appearance) {
      check.record(kCodeFaceAppearanceRecord, policy::kFaceAppearancesEntry, appearance.line,
                   "face appearance names no " + name + " of the package", appearance.id);
    }
  }
}

// Every ID field through which another layer's records name an entity or a
// track.
struct NamingLayer {
  std::string_view entry;
  std::array<const char*, 2> fields;
};
constexpr std::array<NamingLayer, 3> kNamingLayers{{
    {svp::package::kSpatialRegionsEntry, {"entity_id", "track_id"}},
    {svp::package::kMaskIndexRecordPath, {"entity_id", "track_id"}},
    {kRelationshipsEntry, {"source_id", "target_id"}},
}};

// The one relationship a face entity has: its primary crop embedding names it
// as its source.
bool is_crop_embedding_link(const nlohmann::json& relationship) {
  const std::string target = json_string_field(relationship, "target_id").value_or("");
  return is_face_entity_id(target) &&
         json_string_field(relationship, "type") ==
             svp::package::kEmbeddingSourceRelationshipType &&
         json_string_field(relationship, "source_id") ==
             svp::package::embedding_record_id(
                 svp::package::EmbeddingInputKind::entity_primary_crop, target);
}

void check_not_named_elsewhere(const FaceCheck& check) {
  for (const NamingLayer& layer : kNamingLayers) {
    for (const auto& record : check.layers.layer(layer.entry, "id").records) {
      if (layer.entry == kRelationshipsEntry && is_crop_embedding_link(record.value)) continue;
      for (const char* field : layer.fields) {
        const auto id = json_string_field(record.value, field).value_or("");
        if (is_face_entity_id(id) || is_face_track_id(id)) {
          check.record(kCodeFaceAppearanceRecord, layer.entry, record.line,
                       "a region, mask or relationship names a face entity or track", id);
          break;
        }
      }
    }
  }
}

}  // namespace

void check_entities(const FaceCheck& check, std::span<const AppearanceRecord> appearances) {
  check_declared(check, appearances,
                 {.entry = svp::package::kEntitiesEntry,
                  .name = "face entity",
                  .id = &AppearanceRecord::entity_id,
                  .id_field = "entity_id",
                  .is_declared =
                      [](const nlohmann::json& record) {
                        return is_face_entity_id(json_string_field(record, "id").value_or(""));
                      },
                  .check = check_entity});
  check_declared(check, appearances,
                 {.entry = kEntityTracksEntry,
                  .name = "face track",
                  .id = &AppearanceRecord::track_id,
                  .id_field = "track_id",
                  .is_declared = is_face_track,
                  .check = check_track});
  check_not_named_elsewhere(check);
}

}  // namespace svp::validation::face_capture
