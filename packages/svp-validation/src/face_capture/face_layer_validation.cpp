#include "face_capture/face_layer_validation.hpp"

#include "face_capture/absent_layer_check.hpp"
#include "face_capture/appearance_check.hpp"
#include "face_capture/capture_counts_check.hpp"
#include "face_capture/capture_parameters.hpp"
#include "face_capture/capture_record.hpp"
#include "face_capture/detection_check.hpp"
#include "face_capture/entity_check.hpp"
#include "face_capture/face_check.hpp"
#include "face_capture/face_records.hpp"
#include "face_capture/face_schema.hpp"
#include "face_capture/processor_check.hpp"
#include "face_capture/sample_coverage.hpp"
#include "face_capture/snapshot_check.hpp"
#include "face_capture/snapshot_file_check.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <exception>
#include <optional>
#include <string>

namespace svp::validation {
namespace face_capture {
namespace {

namespace policy = svp::vision::face_capture;

// The three record files exist when face capture ran, even without a face
// (RC2 §6, §23.7 rule 2).
void check_files_exist(const FaceCheck& check) {
  for (const std::string_view entry :
       {policy::kFaceAppearancesEntry, policy::kFaceDetectionsEntry,
        policy::kFaceSnapshotsEntry}) {
    if (!check.layers.has_entry(entry)) {
      check.whole_entry(kCodeFaceCaptureState, entry,
                        "face capture ran and a file of its records is missing",
                        std::string{entry});
    }
  }
}

void check_layer_present(const FaceCheck& check, const CaptureRecord& capture,
                         const FaceSchemas& schemas) {
  check_files_exist(check);
  const FaceRecords faces = read_face_records(check, schemas);
  const auto* processor = check_capture_processor(check, capture.state_name);
  const auto parameters =
      processor != nullptr ? read_capture_parameters(check, *processor) : std::nullopt;
  std::optional<SampleCoverage> coverage;
  if (capture.counts.has_value()) {
    check_state_agrees(check, capture);
    check_record_counts(check, *capture.counts, faces);
    if (capture.counts->processor_id != policy::kFaceCaptureProcessorId) {
      check.whole_entry(kCodeFaceCaptureState, policy::kFaceCaptureRecordEntry,
                        "the face capture record does not name the face capture processor");
    }
    if (parameters.has_value()) {
      coverage = check_sampling(check, capture, parameters->sampling);
    }
  }
  const auto* known_parameters = parameters.has_value() ? &*parameters : nullptr;
  check_appearances(check, faces.appearances, known_parameters);
  check_detections(check, faces.appearances, known_parameters,
                   coverage.has_value() ? &*coverage : nullptr);
  check_entities(check, faces.appearances);
  check_snapshots(check, faces.appearances, known_parameters);
  check_snapshot_files(check, faces.appearances);
}

void check_recorded_layer(const FaceCheck& check, const FaceSchemas& schemas) {
  const CaptureRecord capture = read_capture_record(check, schemas);
  switch (capture.state) {
    case CaptureState::disabled:
      check_layer_absent(check, "its face capture was disabled");
      return;
    case CaptureState::completed:
    case CaptureState::partial:
      check_layer_present(check, capture, schemas);
      return;
    case CaptureState::unreadable:
      // What the package should hold is unknown; the record is the finding.
      return;
  }
}

}  // namespace
}  // namespace face_capture

void add_face_layer_findings(ValidationReport& report, const ValidationCodeRegistry& registry,
                             const svp::package::PackageLayout& layout,
                             EmbeddingSourceLayers& layers,
                             const std::filesystem::path& schema_root) {
  EmbeddingFindingAggregator findings;
  const face_capture::FaceCheck check{.layers = layers, .layout = layout, .findings = findings};
  const auto record = svp::vision::face_capture::kFaceCaptureRecordEntry;
  std::optional<face_capture::FaceSchemas> schemas;
  if (layers.has_entry(record)) schemas = face_capture::load_face_schemas(schema_root);
  // Package content never makes the package unreadable: a check that cannot
  // finish is a finding, and the rest of the validator still runs.
  try {
    if (schemas.has_value()) {
      face_capture::check_recorded_layer(check, *schemas);
    } else {
      // The package predates the layer, or its builder has none.
      face_capture::check_layer_absent(check, "it has no provenance/face_capture.json");
    }
  } catch (const std::exception& error) {
    check.whole_entry(kCodeFaceCaptureState, record, "the face checks could not finish",
                      error.what());
  }
  findings.flush(report, registry);
}

}  // namespace svp::validation
