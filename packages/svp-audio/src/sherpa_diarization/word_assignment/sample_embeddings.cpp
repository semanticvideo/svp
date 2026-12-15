#include "types.hpp"

#include <algorithm>

namespace svp::audio::sherpa_diarization_internal::word_assignment {

std::vector<float> compute_embedding_for_sample_range(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const std::vector<float>& samples,
    std::int64_t start_us,
    std::int64_t end_us) {
  if (end_us <= start_us) return {};
  std::int64_t start_sample = start_us * kDiarizationSampleRate / 1000000;
  std::int64_t end_sample = end_us * kDiarizationSampleRate / 1000000;
  start_sample = std::max<std::int64_t>(0, start_sample);
  end_sample = std::min<std::int64_t>(
      static_cast<std::int64_t>(samples.size()), end_sample);
  const std::int64_t num_samples = end_sample - start_sample;
  if (num_samples < kMinSpeakerEmbeddingSamples) return {};

  return word_assignment_vector(extract_slices_embedding(
      api, extractor, embedding_dim, samples, 0, {{start_sample, end_sample}}));
}

}  // namespace svp::audio::sherpa_diarization_internal::word_assignment
