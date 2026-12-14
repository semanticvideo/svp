#include "engine/embedding_build_identity.hpp"

#include "embedding_coverage_record.hpp"

#include "svp/models/model_lock.hpp"
#include "svp/vision/embedding_generation.hpp"

#include <optional>
#include <string>
#include <system_error>

namespace svp::builder::engine {
namespace {

// The root model lock, as the model cache preflight verifies it.
constexpr const char* kModelLockFileName = "model-lock.json";

std::optional<svp::models::ModelLock> root_model_lock(
    const std::filesystem::path& model_cache_dir) {
  const std::filesystem::path path = model_cache_dir / kModelLockFileName;
  std::error_code error;
  if (!std::filesystem::is_regular_file(path, error)) {
    return std::nullopt;
  }
  try {
    return svp::models::load_model_lock(path);
  } catch (const std::exception&) {
    return std::nullopt;  // the preflight reports the malformed lock
  }
}

nlohmann::json model_identity(const std::optional<svp::models::ModelLock>& lock,
                              const std::string& model_id) {
  if (lock) {
    for (const svp::models::ModelLockEntry& entry : lock->models) {
      if (entry.model_id == model_id) {
        return {{"model_id", entry.model_id},
                {"model_bundle_id", entry.model_bundle_id},
                {"bundle_blake3", entry.bundle_blake3.canonical()}};
      }
    }
  }
  return nullptr;
}

}  // namespace

nlohmann::json describe_embedding_build_identity(const std::filesystem::path& model_cache_dir) {
  const std::optional<svp::models::ModelLock> lock = root_model_lock(model_cache_dir);
  // The models the embedding generator resolves by default.
  const svp::vision::EmbeddingGenerationOptions generator;
  return {{"models",
           nlohmann::json::array({model_identity(lock, generator.text_model_id),
                                  model_identity(lock, generator.vision_model_id)})},
          {"policies", {{"coverage_record", kEmbeddingCoverageSchemaVersion}}}};
}

}  // namespace svp::builder::engine
