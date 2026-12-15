#include "private.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace svp::audio::sherpa_diarization_internal {

float cosine_similarity(const std::vector<float>& a, const std::vector<float>& b) {
  float dot = 0.0f, norm_a = 0.0f, norm_b = 0.0f;
  for (std::size_t i = 0; i < a.size(); ++i) {
    dot += a[i] * b[i];
    norm_a += a[i] * a[i];
    norm_b += b[i] * b[i];
  }
  if (norm_a < kZeroEmbeddingNorm || norm_b < kZeroEmbeddingNorm) return 0.0f;
  return dot / (std::sqrt(norm_a) * std::sqrt(norm_b));
}

void normalize_embedding(std::vector<float>& v) {
  float norm = 0.0f;
  for (float x : v) norm += x * x;
  norm = std::sqrt(norm);
  if (norm > kZeroEmbeddingNorm) {
    for (float& x : v) x /= norm;
  }
}

namespace {

// A finite vector with a direction.
bool usable_embedding(const std::vector<float>& embedding) {
  float norm = 0.0f;
  for (const float value : embedding) {
    if (!std::isfinite(value)) return false;
    norm += value * value;
  }
  return std::isfinite(norm) && norm > kZeroEmbeddingNorm;
}

}  // namespace

std::vector<DiarizationSampleRange> bounded_embedding_slices(
    std::size_t sample_base,
    std::size_t sample_count,
    const std::vector<SherpaDiarizationSegment>& speaker_segments,
    SharedSamples shared) {
  const auto first_sample = static_cast<std::int64_t>(sample_base);
  const auto sample_limit = static_cast<std::int64_t>(sample_base + sample_count);
  std::vector<DiarizationSampleRange> slices;
  std::int64_t total = 0;
  for (const auto& seg : speaker_segments) {
    std::int64_t start = std::max(
        static_cast<std::int64_t>(seg.start_sec * 16000.0f), first_sample);
    if (shared == SharedSamples::once && !slices.empty()) {
      start = std::max(start, slices.back().end);
    }
    const std::int64_t end = std::min(
        static_cast<std::int64_t>(seg.end_sec * 16000.0f), sample_limit);
    const std::int64_t num_samples = end - start;
    if (num_samples < kMinSpeakerEmbeddingSamples) continue;

    if (total + num_samples > kMaxSpeakerEmbeddingSamples) {
      const std::int64_t room = kMaxSpeakerEmbeddingSamples - total;
      if (room > 0) slices.push_back({start, start + room});
      break;
    }
    slices.push_back({start, end});
    total += num_samples;
  }
  return slices;
}

ExtractedSpeakerEmbedding extract_slices_embedding(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const std::vector<float>& all_samples,
    std::size_t sample_base,
    const std::vector<DiarizationSampleRange>& slices) {
  ExtractedSpeakerEmbedding extracted;
  std::vector<float> concatenated;
  concatenated.reserve(static_cast<std::size_t>(kMaxSpeakerEmbeddingSamples));
  const auto base = static_cast<std::int64_t>(sample_base);
  for (const DiarizationSampleRange& slice : slices) {
    concatenated.insert(concatenated.end(),
                        all_samples.data() + (slice.start - base),
                        all_samples.data() + (slice.end - base));
  }
  if (concatenated.size() < static_cast<std::size_t>(kMinSpeakerEmbeddingSamples)) {
    extracted.status = DiarizationEmbeddingStatus::below_minimum;
    return extracted;
  }
  extracted.status = DiarizationEmbeddingStatus::extractor_failed;

  const SherpaOnnxOnlineStream* stream = api.emb_create_stream(extractor);
  if (!stream) {
    return extracted;
  }

  api.stream_accept(stream, 16000, concatenated.data(),
                    static_cast<int32_t>(concatenated.size()));
  api.stream_input_finished(stream);

  if (api.emb_is_ready(extractor, stream)) {
    const float* emb = api.emb_compute(extractor, stream);
    if (emb) {
      extracted.vector.assign(emb, emb + embedding_dim);
      api.emb_destroy_vec(emb);
    }
  }
  api.stream_destroy(stream);

  if (extracted.vector.empty()) {
    return extracted;
  }
  if (usable_embedding(extracted.vector)) {
    extracted.status = DiarizationEmbeddingStatus::embedded;
  }
  normalize_embedding(extracted.vector);
  return extracted;
}

std::vector<float> word_assignment_vector(ExtractedSpeakerEmbedding extracted) {
  if (extracted.status == DiarizationEmbeddingStatus::extractor_failed) {
    throw WordVoiceError(
        "sherpa-onnx speaker embedding extractor returned no usable voice for enough speech when "
        "the words were compared with the speakers' voices; speakers cannot be told apart");
  }
  return std::move(extracted.vector);
}

std::vector<float> compute_bounded_speaker_embedding(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const std::vector<float>& all_samples,
    std::size_t sample_base,
    const std::vector<SherpaDiarizationSegment>& speaker_segments) {
  std::vector<float> vector = word_assignment_vector(extract_slices_embedding(
      api, extractor, embedding_dim, all_samples, sample_base,
      bounded_embedding_slices(sample_base, all_samples.size(), speaker_segments,
                               SharedSamples::repeated)));
  if (vector.empty()) vector.assign(static_cast<std::size_t>(embedding_dim), 0.0f);
  return vector;
}

bool has_embedding_signal(const std::vector<float>& embedding) {
  for (float value : embedding) {
    if (std::abs(value) > 1e-6f) return true;
  }
  return false;
}

}  // namespace svp::audio::sherpa_diarization_internal
