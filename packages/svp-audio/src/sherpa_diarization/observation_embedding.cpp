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

ObservationEmbedding embed_observation(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const std::vector<float>& all_samples,
    std::size_t sample_base,
    const std::vector<SherpaDiarizationSegment>& speaker_segments) {
  const std::vector<DiarizationSampleRange> diarization_slices =
      bounded_embedding_slices(sample_base, all_samples.size(), speaker_segments,
                               SharedSamples::repeated);
  const std::vector<DiarizationSampleRange> voice_slices =
      bounded_embedding_slices(sample_base, all_samples.size(), speaker_segments,
                               SharedSamples::once);

  ObservationEmbedding observation;
  ExtractedSpeakerEmbedding extracted = extract_slices_embedding(
      api, extractor, embedding_dim, all_samples, sample_base, diarization_slices);
  observation.diarization =
      extracted.vector.empty()
          ? std::vector<float>(static_cast<std::size_t>(embedding_dim), 0.0f)
          : extracted.vector;
  if (voice_slices != diarization_slices) {
    extracted = extract_slices_embedding(api, extractor, embedding_dim, all_samples, sample_base,
                                         voice_slices);
  }
  observation.voice.status = extracted.status;
  observation.voice.sample_ranges = canonical_ranges(voice_slices);
  if (extracted.status == DiarizationEmbeddingStatus::embedded) {
    observation.voice.embedding = std::move(extracted.vector);
  }
  return observation;
}

}  // namespace svp::audio::sherpa_diarization_internal
