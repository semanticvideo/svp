#pragma once

// The two models of face capture: YuNet finds faces, SFace tells them apart.
// Both run on the CPU provider. A session keeps no state between calls.

#include "svp/models/runtime.hpp"
#include "svp/models/thread_plan.hpp"

#include <filesystem>
#include <memory>
#include <string>

namespace svp::vision::face_capture {

struct FaceModelOptions {
  std::string execution_provider = "cpu";
  // Both models, which run one after the other.
  svp::models::OrtThreadCounts threads;

  bool operator==(const FaceModelOptions&) const = default;
};

struct FaceModel {
  std::unique_ptr<svp::models::OnnxSession> session;
  std::string model_id;
  std::string model_bundle_id;
  // Lowercase hex without a prefix.
  std::string bundle_blake3;
};

struct FaceModels {
  FaceModel detector;
  FaceModel matcher;
};

// Loads both bundles after checking their files against their manifests.
// Throws FaceCaptureError (face_window_outcome.hpp) naming the bundle that is
// missing, damaged, or does not load.
[[nodiscard]] FaceModels load_face_models(const std::filesystem::path& model_cache_root,
                                          const FaceModelOptions& options);

}  // namespace svp::vision::face_capture
