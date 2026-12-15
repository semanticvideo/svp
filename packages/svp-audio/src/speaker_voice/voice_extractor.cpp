#include "speaker_voice/voice_extractor.hpp"

#include "sherpa_diarization/private.hpp"
#include "sherpa_diarization/window_map.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"
#include "svp/models/manifest.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/models/verification.hpp"

#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

namespace svp::audio::speaker_voice {
namespace {

namespace selection = voice_selection;
using namespace sherpa_diarization_internal;

}  // namespace

VoiceExtractor::VoiceExtractor(const std::filesystem::path& model_cache_root,
                               const svp::models::SherpaThreadCounts& threads)
    : threads_(threads) {
  bundle_dir_ = model_cache_root / svp::models::kSherpaOnnxDiarizationModelId;
  std::optional<svp::models::ModelBundleManifest> loaded;
  try {
    loaded = svp::models::load_model_bundle_manifest(bundle_dir_ / "model.svpmodel.json");
  } catch (const std::exception& error) {
    throw SpeakerVoiceEmbeddingError(std::string("the voice model bundle is not available: ") +
                                     error.what());
  }
  const svp::models::ModelBundleManifest& manifest = *loaded;
  const svp::models::VerificationReport report =
      svp::models::verify_manifest_files(manifest, bundle_dir_);
  if (!report.ok()) {
    std::string causes;
    for (const auto& issue : report.issues) {
      if (issue.severity == svp::models::VerificationSeverity::error) {
        causes += (causes.empty() ? "" : "; ") + issue.message;
      }
    }
    throw SpeakerVoiceEmbeddingError("the voice model bundle does not verify: " + causes);
  }
  if (manifest.model_id != svp::models::kSherpaOnnxDiarizationModelId) {
    throw SpeakerVoiceEmbeddingError("the voice model bundle holds " + manifest.model_id);
  }
  for (const auto& file : manifest.files) {
    if (file.role == kVoiceEmbeddingModelFileRole) {
      embedding_file_ = (bundle_dir_ / file.path).string();
      identity_.model_file_blake3 = file.blake3.hex_value();
    }
  }
  if (embedding_file_.empty()) {
    throw SpeakerVoiceEmbeddingError("the voice model bundle names no embedding file");
  }
  identity_.model_id = manifest.model_id;
  identity_.model_bundle_id = manifest.model_bundle_id;
  identity_.model_blake3 = manifest.bundle_blake3.hex_value();
  identity_.source_slug = manifest.source_slug.value_or("");
}

VoiceExtractor::~VoiceExtractor() {
  if (extractor_) get_api().emb_destroy(extractor_);
}

void VoiceExtractor::load() {
  if (extractor_) return;
  if (threads_.embedding <= 0) {
    throw SpeakerVoiceEmbeddingError("the voice extractor needs a positive thread count");
  }
  if (!is_sherpa_diarization_available()) {
    throw SpeakerVoiceEmbeddingError("the sherpa-onnx C API library is not available");
  }
  const SherpaDiarizationApi& api = get_api();
  if (!embedding_api_available(api)) {
    throw SpeakerVoiceEmbeddingError("the sherpa-onnx embedding extractor API is not available");
  }
  const DiarizationModelFiles files{.segmentation = {}, .embedding = embedding_file_};
  const SherpaOnnxSpeakerEmbeddingExtractorConfig config =
      diarization_extractor_config(files, threads_);
  extractor_ = api.emb_create(&config);
  if (!extractor_) {
    throw SpeakerVoiceEmbeddingError("sherpa-onnx could not create the voice extractor");
  }
  const int32_t dimension = api.emb_dim(extractor_);
  if (dimension != static_cast<int32_t>(kVoiceEmbeddingDimension)) {
    throw SpeakerVoiceEmbeddingError("the voice extractor returns " + std::to_string(dimension) +
                                     " values, not " + std::to_string(kVoiceEmbeddingDimension));
  }
}

std::vector<float> VoiceExtractor::embed(const std::vector<float>& samples) {
  load();
  const SherpaDiarizationApi& api = get_api();
  const SherpaOnnxOnlineStream* stream = api.emb_create_stream(extractor_);
  if (!stream) {
    throw SpeakerVoiceEmbeddingError("sherpa-onnx could not create a voice stream");
  }
  api.stream_accept(stream, selection::kVoiceContractSampleRateHz, samples.data(),
                    static_cast<int32_t>(samples.size()));
  api.stream_input_finished(stream);
  std::vector<float> vector;
  if (api.emb_is_ready(extractor_, stream)) {
    if (const float* values = api.emb_compute(extractor_, stream)) {
      vector.assign(values, values + kVoiceEmbeddingDimension);
      api.emb_destroy_vec(values);
    }
  }
  api.stream_destroy(stream);
  return checked_unit_vector(std::move(vector));
}

std::vector<float> VoiceExtractor::checked_unit_vector(std::vector<float> vector) {
  if (vector.size() != kVoiceEmbeddingDimension) {
    throw SpeakerVoiceEmbeddingError("the voice extractor returned no vector on sufficient input");
  }
  float sum = 0.0f;
  for (const float value : vector) {
    if (!std::isfinite(value)) {
      throw SpeakerVoiceEmbeddingError("the voice extractor returned a non-finite value");
    }
    sum += value * value;
  }
  const float norm = std::sqrt(sum);
  if (!std::isfinite(norm) || norm <= kZeroEmbeddingNorm) {
    throw SpeakerVoiceEmbeddingError("the voice extractor returned a zero vector");
  }
  for (float& value : vector) value /= norm;
  return vector;
}

}  // namespace svp::audio::speaker_voice
