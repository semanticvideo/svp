#include "face_capture/face_records.hpp"

#include "svp/vision/face_capture/face_record_names.hpp"

#include <unordered_map>
#include <utility>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;

// The typed readers below run after the schema check, so every field exists
// with its type.

NormalizedBox normalized_box(const nlohmann::json& value) {
  NormalizedBox box{};
  for (std::size_t edge = 0; edge < box.size(); ++edge) box[edge] = value[edge].get<double>();
  return box;
}

AppearanceRecord appearance_record(const JsonLineRecord& record, std::size_t number) {
  const auto& value = record.value;
  return {.line = record.line,
          .number = number,
          .id = value.at("id").get<std::string>(),
          .shot_id = value.at("shot_id").get<std::string>(),
          .entity_id = value.at("entity_id").get<std::string>(),
          .track_id = value.at("track_id").get<std::string>(),
          .start_us = value.at("start_us").get<std::int64_t>(),
          .end_us = value.at("end_us").get<std::int64_t>(),
          .start_frame_id = value.at("start_frame_id").get<std::string>(),
          .end_frame_id = value.at("end_frame_id").get<std::string>(),
          .detection_count = value.at("detection_count").get<std::int64_t>(),
          .snapshot_ids = value.at("snapshot_ids").get<std::vector<std::string>>(),
          .processor_id = value.at("processor_id").get<std::string>()};
}

DetectionRecord detection_record(const JsonLineRecord& record) {
  const auto& value = record.value;
  return {.line = record.line,
          .id = value.at("id").get<std::string>(),
          .frame_id = value.at("frame_id").get<std::string>(),
          .sample_time_us = value.at("sample_time_us").get<std::int64_t>(),
          .box_px = value.at("box_px").get<PixelBox>(),
          .box_norm = normalized_box(value.at("box_norm")),
          .confidence = value.at("confidence").get<double>()};
}

SnapshotRecord snapshot_record(const JsonLineRecord& record) {
  const auto& value = record.value;
  return {.line = record.line,
          .id = value.at("id").get<std::string>(),
          .detection_id = value.at("detection_id").get<std::string>(),
          .rank = value.at("rank").get<std::int64_t>(),
          .path = value.at("path").get<std::string>(),
          .width = value.at("width").get<std::int64_t>(),
          .height = value.at("height").get<std::int64_t>(),
          .bytes = value.at("bytes").get<std::int64_t>(),
          .blake3 = value.at("blake3").get<std::string>(),
          .crop_box_norm = normalized_box(value.at("crop_box_norm"))};
}

// One of the three files: what it is called, and how its defects are coded.
struct RecordFile {
  std::string_view entry;
  std::string_view schema_name;
  std::string_view code;
};

constexpr RecordFile kAppearanceFile{policy::kFaceAppearancesEntry, kAppearanceSchema,
                                     kCodeFaceAppearanceRecord};
constexpr RecordFile kDetectionFile{policy::kFaceDetectionsEntry, kDetectionSchema,
                                    kCodeFaceAppearanceRecord};
constexpr RecordFile kSnapshotFile{policy::kFaceSnapshotsEntry, kSnapshotSchema,
                                   kCodeFaceSnapshotPayload};

const SourceLayer& readable_layer(const FaceCheck& check, const RecordFile& file) {
  const auto& layer = check.layers.layer(file.entry, "id");
  if (layer.present && !layer.readable()) {
    check.whole_entry(file.code, file.entry, "the records are not readable JSON lines",
                      layer.error);
  }
  return layer;
}

std::string subject_of(const JsonLineRecord& record) {
  return json_string_field(record.value, "id").value_or("line " + std::to_string(record.line));
}

// Reports the record when it does not fit `schema`.
bool fits_schema(const FaceCheck& check, const RecordFile& file, const JsonLineRecord& record,
                 const nlohmann::json& schema) {
  const auto defect = schema_defect(record.value, schema);
  if (!defect.has_value()) return true;
  check.record(file.code, file.entry, record.line,
               "record violates " + std::string{file.schema_name},
               subject_of(record) + " at " + *defect);
  return false;
}

// Walks a file of records that each belong to an appearance, in file order,
// and checks that the IDs are those of the records' places (RC2 §13.5.1
// rules 2 and 3). `expected_id(number, position)` names the position-th
// record of appearance `number`; `keep(appearance, record, readable)` takes
// each record that has an appearance.
template <typename ExpectedId, typename Keep>
void read_owned_records(const FaceCheck& check, const RecordFile& file,
                        const nlohmann::json& schema, FaceRecords& faces,
                        const std::unordered_map<std::string, std::size_t>& appearance_by_id,
                        ExpectedId expected_id, Keep keep) {
  const auto& appearances = check.layers.layer(policy::kFaceAppearancesEntry, "id");
  std::vector<std::size_t> positions(faces.appearances.size(), 0);
  std::size_t last_number = 0;
  for (const auto& record : readable_layer(check, file).records) {
    const bool readable = fits_schema(check, file, record, schema);
    const auto owner_id = json_string_field(record.value, "appearance_id");
    if (!owner_id.has_value()) continue;  // The schema finding names it.
    const auto owner = appearance_by_id.find(*owner_id);
    if (owner == appearance_by_id.end()) {
      // An appearance that is there and not readable has its own finding.
      if (readable && appearances.find(*owner_id) == nullptr) {
        check.record(file.code, file.entry, record.line, "record belongs to no face appearance",
                     subject_of(record));
      }
      continue;
    }
    AppearanceRecord& appearance = faces.appearances[owner->second];
    const std::size_t position = ++positions[owner->second];
    if (appearance.number < last_number) {
      check.record(file.code, file.entry, record.line, "records are not in ID order",
                   subject_of(record));
    }
    last_number = appearance.number;
    if (readable &&
        json_string_field(record.value, "id") != expected_id(appearance.number, position)) {
      check.record(file.code, file.entry, record.line,
                   "record's ID is not that of its place in its face appearance",
                   subject_of(record));
    }
    keep(appearance, record, readable);
  }
}

}  // namespace

FaceRecords read_face_records(const FaceCheck& check, const FaceSchemas& schemas) {
  FaceRecords faces;
  std::unordered_map<std::string, std::size_t> appearance_by_id;
  for (const auto& record : readable_layer(check, kAppearanceFile).records) {
    ++faces.appearance_count;
    if (!fits_schema(check, kAppearanceFile, record, schemas.appearance)) continue;
    auto appearance = appearance_record(record, faces.appearance_count);
    // The first record wins when an ID repeats; the others are out of order.
    appearance_by_id.emplace(appearance.id, faces.appearances.size());
    faces.appearances.push_back(std::move(appearance));
  }

  read_owned_records(check, kDetectionFile, schemas.detection, faces, appearance_by_id,
                     policy::face_detection_id,
                     [](AppearanceRecord& appearance, const JsonLineRecord& record, bool readable) {
                       if (readable) {
                         appearance.detections.push_back(detection_record(record));
                       } else {
                         ++appearance.unreadable_detections;
                       }
                     });
  read_owned_records(check, kSnapshotFile, schemas.snapshot, faces, appearance_by_id,
                     policy::face_snapshot_id,
                     [](AppearanceRecord& appearance, const JsonLineRecord& record, bool readable) {
                       if (readable) {
                         appearance.snapshots.push_back(snapshot_record(record));
                       } else {
                         ++appearance.unreadable_snapshots;
                       }
                     });
  faces.detection_count = check.layers.layer(policy::kFaceDetectionsEntry, "id").records.size();
  faces.snapshot_count = check.layers.layer(policy::kFaceSnapshotsEntry, "id").records.size();
  return faces;
}

}  // namespace svp::validation::face_capture
