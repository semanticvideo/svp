#include "face_capture/absent_layer_check.hpp"

#include "face_capture/face_ids.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

namespace svp::validation::face_capture {

namespace policy = svp::vision::face_capture;

std::vector<std::string> snapshot_files(const svp::package::PackageLayout& layout) {
  std::vector<std::string> files;
  for (auto entry = layout.entries.lower_bound(std::string{policy::kFaceSnapshotFolder});
       entry != layout.entries.end() && entry->starts_with(policy::kFaceSnapshotFolder);
       ++entry) {
    // The folder's own ZIP entry is no file.
    if (*entry != policy::kFaceSnapshotFolder) files.push_back(*entry);
  }
  return files;
}

void check_layer_absent(const FaceCheck& check, std::string_view reason) {
  const std::string although = " although " + std::string{reason};
  for (const std::string_view entry :
       {policy::kFaceAppearancesEntry, policy::kFaceDetectionsEntry,
        policy::kFaceSnapshotsEntry}) {
    if (check.layers.has_entry(entry)) {
      check.whole_entry(kCodeFaceCaptureState, entry, "the package has a face file" + although,
                        std::string{entry});
    }
  }
  for (const auto& file : snapshot_files(check.layout)) {
    check.whole_entry(kCodeFaceCaptureState, file, "the package has a face snapshot" + although,
                      file);
  }
  for (const auto& entity : check.layers.layer(svp::package::kEntitiesEntry, "id").records) {
    const auto id = json_string_field(entity.value, "id").value_or("");
    if (is_face_entity_id(id)) {
      check.record(kCodeFaceCaptureState, svp::package::kEntitiesEntry, entity.line,
                   "the package declares a face entity" + although, id);
    }
  }
  for (const auto& track : check.layers.layer(kEntityTracksEntry, "id").records) {
    if (is_face_track(track.value)) {
      check.record(kCodeFaceCaptureState, kEntityTracksEntry, track.line,
                   "the package declares a face track" + although,
                   json_string_field(track.value, "id").value_or(""));
    }
  }
  for (const auto& processor : check.layers.layer(svp::package::kProcessorsEntry, "id").records) {
    const auto id = json_string_field(processor.value, "id").value_or("");
    if (id == policy::kFaceCaptureProcessorId) {
      check.record(kCodeFaceCaptureState, svp::package::kProcessorsEntry, processor.line,
                   "the package has a face capture processor record" + although, id);
    }
  }
}

}  // namespace svp::validation::face_capture
