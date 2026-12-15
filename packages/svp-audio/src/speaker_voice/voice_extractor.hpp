#pragma once

// The pinned voice model: its verified identity and, once needed, its
// sherpa-onnx extractor. Every failure throws SpeakerVoiceEmbeddingError, and
// one of the extractor itself VoiceExtractorError: voice embedding never falls
// back to an omission.

#include "svp/audio/speaker_voice_embedding.hpp"
#include "svp/models/thread_plan.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace svp::audio::speaker_voice {

class VoiceExtractor {
 public:
  // Verifies the model bundle; loads nothing.
  VoiceExtractor(const std::filesystem::path& model_cache_root,
                 const svp::models::SherpaThreadCounts& threads);
  ~VoiceExtractor();
  VoiceExtractor(const VoiceExtractor&) = delete;
  VoiceExtractor& operator=(const VoiceExtractor&) = delete;

  [[nodiscard]] const SpeakerVoiceModelIdentity& identity() const { return identity_; }

  // Runs the extractor once over `samples`, loading it first when needed, and
  // returns checked_unit_vector of its output.
  [[nodiscard]] std::vector<float> embed(const std::vector<float>& samples);

  // `vector` L2-normalized in dimension order, or a throw when it is not one
  // finite, nonzero vector of the contract dimension.
  [[nodiscard]] static std::vector<float> checked_unit_vector(std::vector<float> vector);

 private:
  void load();

  svp::models::SherpaThreadCounts threads_;
  std::filesystem::path bundle_dir_;
  std::string embedding_file_;
  SpeakerVoiceModelIdentity identity_;
  const void* extractor_ = nullptr;
};

}  // namespace svp::audio::speaker_voice
