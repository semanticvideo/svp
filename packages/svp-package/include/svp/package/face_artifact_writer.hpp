#pragma once

// The face appearance layer's own files (RC2 §13.5.1, §18.4), written to
// staging by the stage that captured the faces:
//
//   entities/face_appearances.jsonl, face_detections.jsonl, face_snapshots.jsonl
//   entities/face_snapshots/facesnap_N_<rank>.jpg
//   provenance/face_capture.json
//
// The face entities and tracks come later, when the package's entity files
// are final (face_entity_writer.hpp).

#include "svp/vision/face_capture/face_appearance_builder.hpp"
#include "svp/vision/face_capture/face_capture_parameters.hpp"
#include "svp/vision/frame_catalog.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <string>

namespace svp::package {

struct FaceArtifactInputs {
  const svp::vision::face_capture::FaceCaptureResult& faces;
  const svp::vision::face_capture::FaceCaptureParameters& parameters;
  // The canonical analysis raster box_px is on.
  svp::vision::face_capture::FrameSize raster;
  // Holds every examined sample.
  const svp::vision::FrameCatalog& frames;
  // Where the models that ran are, for their identity.
  std::filesystem::path model_cache_root;
  std::string execution_provider;
};

// Returns the face capture processor record, for the caller to stage. Throws
// svp::vision::face_capture::FaceCaptureError when a file cannot be written
// or a model has no readable manifest, which fails the build.
[[nodiscard]] nlohmann::json write_face_artifacts(const std::filesystem::path& staging_dir,
                                                  const FaceArtifactInputs& inputs);

// provenance/face_capture.json of a build that did not capture faces. Throws
// FaceCaptureError when it cannot be written.
void write_face_capture_disabled(const std::filesystem::path& staging_dir);

}  // namespace svp::package
