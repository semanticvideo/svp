#include "engine/embedding_build_identity.hpp"

#include "embedding_coverage_record.hpp"

#include "svp/audio/sherpa_diarization.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"
#include "svp/models/model_lock.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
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
  // The text and vision models the embedding generator resolves by default,
  // and the voice model.
  const svp::vision::EmbeddingGenerationOptions generator;
  return {{"models",
           nlohmann::json::array(
               {model_identity(lock, generator.text_model_id),
                model_identity(lock, generator.vision_model_id),
                model_identity(lock, svp::models::kSherpaOnnxDiarizationModelId)})},
          {"policies",
           {{"coverage_record", kEmbeddingCoverageSchemaVersion},
            {"speaker_grouping", svp::audio::kSpeakerGroupingPolicy},
            {"speaker_voice_selection", svp::audio::voice_selection::kBoundedFinalSpeakerPcmV1.id},
            {"voice_observation_selection",
             svp::audio::voice_selection::kDiarizationObservationSamplesV1}}}};
}

}  // namespace svp::builder::engine
