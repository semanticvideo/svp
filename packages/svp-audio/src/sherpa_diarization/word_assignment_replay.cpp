#include "private.hpp"
#include "window_map.hpp"

#include <filesystem>
#include <stdexcept>

namespace svp::audio {

using namespace sherpa_diarization_internal;

std::vector<std::string> replay_word_speaker_assignments(
    const std::filesystem::path& wav_path,
    const std::filesystem::path& model_dir,
    const svp::models::SherpaThreadCounts& threads,
    const std::vector<AsrWord>& words,
    const SherpaDiarizationResult& diar_result) {
  if (words.empty() || diar_result.final_speaker_count <= 1 ||
      diar_result.segments.empty()) {
    return {};
  }

  const SherpaDiarizationApi& api = get_api();
  if (!api.lib_handle || !embedding_api_available(api)) {
    throw std::runtime_error("sherpa-onnx embedding extractor C API not available");
  }
  const DiarizationModelFiles files = diarization_model_files(model_dir);
  if (!std::filesystem::exists(files.embedding)) {
    throw std::runtime_error("embedding model not found: " + files.embedding);
  }
  const PcmS16MonoWavInfo wav_info = read_pcm_s16le_mono_wav_info(wav_path);

  const SherpaOnnxSpeakerEmbeddingExtractorConfig config =
      diarization_extractor_config(files, threads);
  struct ExtractorOwner {
    const SherpaDiarizationApi& api;
    const void* extractor;
    ~ExtractorOwner() {
      if (extractor) api.emb_destroy(extractor);
    }
  } owner{api, api.emb_create(&config)};
  if (!owner.extractor) {
    throw std::runtime_error("sherpa-onnx failed to create speaker embedding extractor");
  }
  const int32_t embedding_dim = api.emb_dim(owner.extractor);
  if (embedding_dim <= 0) {
    throw std::runtime_error("sherpa-onnx speaker embedding extractor has no output dimension");
  }
  return assign_word_speakers_with_extractor(api, owner.extractor, embedding_dim, wav_info, words,
                                             diar_result);
}

}  // namespace svp::audio
