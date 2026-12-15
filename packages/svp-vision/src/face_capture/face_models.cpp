#include "svp/vision/face_capture/face_models.hpp"

#include "svp/models/cache.hpp"
#include "svp/models/manifest.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/models/verification.hpp"
#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <algorithm>
#include <exception>

namespace svp::vision::face_capture {
namespace {

constexpr char kManifestFileName[] = "model.svpmodel.json";

[[noreturn]] void fail(const std::string& model_id, const std::string& reason) {
  throw FaceCaptureError("face capture cannot use model " + model_id + ": " + reason);
}

void require_intact(const svp::models::ModelBundleManifest& manifest,
                    const std::filesystem::path& bundle_dir, const std::string& model_id) {
  const auto report = svp::models::verify_manifest_files(manifest, bundle_dir);
  for (const auto& issue : report.issues) {
    if (issue.severity == svp::models::VerificationSeverity::error) fail(model_id, issue.message);
  }
}

FaceModel load_face_model(const std::filesystem::path& model_cache_root,
                          const std::string& model_id, const FaceModelOptions& options) {
  const auto bundle_dir = svp::models::find_model_bundle_dir(model_cache_root, model_id);
  if (!bundle_dir) fail(model_id, "it is not installed in " + model_cache_root.string());
  try {
    const auto manifest =
        svp::models::load_model_bundle_manifest(*bundle_dir / kManifestFileName);
    if (manifest.model_id != model_id) fail(model_id, "its bundle holds " + manifest.model_id);
    require_intact(manifest, *bundle_dir, model_id);
    const auto& providers = manifest.supported_execution_providers;
    if (std::find(providers.begin(), providers.end(), options.execution_provider) ==
        providers.end()) {
      fail(model_id, "it does not support the execution provider " + options.execution_provider);
    }
    svp::models::OnnxSessionOptions session_options;
    session_options.execution_provider = options.execution_provider;
    session_options.threads = options.threads;
    return {.session = std::make_unique<svp::models::OnnxSession>(
                svp::models::OnnxSession::load(manifest, *bundle_dir, session_options)),
            .model_id = manifest.model_id,
            .model_bundle_id = manifest.model_bundle_id,
            .bundle_blake3 = manifest.bundle_blake3.hex_value()};
  } catch (const FaceCaptureError&) {
    throw;
  } catch (const std::exception& error) {
    fail(model_id, error.what());
  }
}

}  // namespace

FaceModels load_face_models(const std::filesystem::path& model_cache_root,
                            const FaceModelOptions& options) {
  return {.detector = load_face_model(model_cache_root, svp::models::kYunetFaceDetectorModelId,
                                      options),
          .matcher = load_face_model(model_cache_root, svp::models::kSfaceFaceMatcherModelId,
                                     options)};
}

}  // namespace svp::vision::face_capture
