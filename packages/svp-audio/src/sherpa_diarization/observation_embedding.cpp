#include "observation_embedding.hpp"

#include <utility>

namespace svp::audio::sherpa_diarization_internal {
namespace {

// Ascending ranges with touching neighbors merged.
std::vector<DiarizationSampleRange> canonical_ranges(
    const std::vector<DiarizationSampleRange>& slices) {
  std::vector<DiarizationSampleRange> ranges;
  for (const DiarizationSampleRange& slice : slices) {
    if (!ranges.empty() && ranges.back().end == slice.start) {
      ranges.back().end = slice.end;
    } else {
      ranges.push_back(slice);
    }
  }
  return ranges;
}

}  // namespace

DiarizationObservationVoice embed_observation(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const std::vector<float>& all_samples,
    std::size_t sample_base,
    const std::vector<SherpaDiarizationSegment>& speech) {
  const std::vector<DiarizationSampleRange> slices = bounded_embedding_slices(
      sample_base, all_samples.size(), speech, SharedSamples::once);
  ExtractedSpeakerEmbedding extracted = extract_slices_embedding(
      api, extractor, embedding_dim, all_samples, sample_base, slices);
  DiarizationObservationVoice voice;
  voice.status = extracted.status;
  voice.sample_ranges = canonical_ranges(slices);
  if (extracted.status == DiarizationEmbeddingStatus::embedded) {
    voice.embedding = std::move(extracted.vector);
  }
  return voice;
}

}  // namespace svp::audio::sherpa_diarization_internal
