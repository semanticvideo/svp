#include "private.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace svp::audio::sherpa_diarization_internal {

float cosine_similarity(const std::vector<float>& a, const std::vector<float>& b) {
  float dot = 0.0f, norm_a = 0.0f, norm_b = 0.0f;
  for (std::size_t i = 0; i < a.size(); ++i) {
    dot += a[i] * b[i];
    norm_a += a[i] * a[i];
    norm_b += b[i] * b[i];
  }
  if (norm_a < 1e-12f || norm_b < 1e-12f) return 0.0f;
  return dot / (std::sqrt(norm_a) * std::sqrt(norm_b));
}

void normalize_embedding(std::vector<float>& v) {
  float norm = 0.0f;
  for (float x : v) norm += x * x;
  norm = std::sqrt(norm);
  if (norm > 1e-12f) {
    for (float& x : v) x /= norm;
  }
}

namespace {

bool usable_embedding(const std::vector<float>& embedding) {
  float norm = 0.0f;
  for (const float value : embedding) {
    if (!std::isfinite(value)) return false;
    norm += value * value;
  }
  return std::isfinite(norm) && norm > 1e-12f;
}

// Appends [start, end) to `ranges`, merging a range that touches the last.
void append_fed_range(std::vector<DiarizationSampleRange>& ranges, std::int64_t start,
                      std::int64_t end) {
  if (!ranges.empty() && ranges.back().end == start) {
    ranges.back().end = end;
  } else {
    ranges.push_back({start, end});
  }
}

}  // namespace

BoundedSpeakerEmbedding measure_bounded_speaker_embedding(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const std::vector<float>& all_samples,
    std::size_t sample_base,
    const std::vector<SherpaDiarizationSegment>& speaker_segments) {
  BoundedSpeakerEmbedding result;
  std::vector<float> concatenated;
  concatenated.reserve(static_cast<std::size_t>(kMaxSpeakerEmbeddingSamples));

  const auto base = static_cast<std::int64_t>(sample_base);
  const std::int64_t sample_limit = base + static_cast<std::int64_t>(all_samples.size());
  // No sample is fed twice: a slice starts no earlier than the previous one
  // ended.
  std::int64_t fed_until = base;
  for (const auto& seg : speaker_segments) {
    std::int64_t absolute_start =
        static_cast<std::int64_t>(seg.start_sec * 16000.0f);
    std::int64_t absolute_end =
        static_cast<std::int64_t>(seg.end_sec * 16000.0f);
    absolute_start = std::max(absolute_start, fed_until);
    if (absolute_end > sample_limit) absolute_end = sample_limit;
    const std::int64_t num_samples = absolute_end - absolute_start;
    if (num_samples < kMinSpeakerEmbeddingSamples) continue;

    const auto taken = std::min<std::int64_t>(
        num_samples,
        kMaxSpeakerEmbeddingSamples - static_cast<std::int64_t>(concatenated.size()));
    if (taken <= 0) break;
    const std::size_t relative_start = static_cast<std::size_t>(absolute_start - base);
    concatenated.insert(concatenated.end(), all_samples.data() + relative_start,
                        all_samples.data() + relative_start + static_cast<std::size_t>(taken));
    append_fed_range(result.fed_ranges, absolute_start, absolute_start + taken);
    fed_until = absolute_start + taken;
    if (taken < num_samples) break;
  }

  if (concatenated.size() < static_cast<std::size_t>(kMinSpeakerEmbeddingSamples)) {
    result.status = DiarizationEmbeddingStatus::below_minimum;
    return result;
  }
  result.status = DiarizationEmbeddingStatus::extractor_failed;

  const SherpaOnnxOnlineStream* stream = api.emb_create_stream(extractor);
  if (!stream) {
    return result;
  }

  api.stream_accept(stream, 16000, concatenated.data(),
                    static_cast<int32_t>(concatenated.size()));
  api.stream_input_finished(stream);

  if (api.emb_is_ready(extractor, stream)) {
    const float* emb = api.emb_compute(extractor, stream);
    if (emb) {
      result.embedding.assign(emb, emb + embedding_dim);
      api.emb_destroy_vec(emb);
    }
  }
  api.stream_destroy(stream);

  if (result.embedding.empty()) {
    return result;
  }
  if (usable_embedding(result.embedding)) {
    result.status = DiarizationEmbeddingStatus::embedded;
  }
  normalize_embedding(result.embedding);
  return result;
}

std::vector<float> compute_bounded_speaker_embedding(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const std::vector<float>& all_samples,
    std::size_t sample_base,
    const std::vector<SherpaDiarizationSegment>& speaker_segments) {
  BoundedSpeakerEmbedding measured = measure_bounded_speaker_embedding(
      api, extractor, embedding_dim, all_samples, sample_base, speaker_segments);
  if (measured.embedding.empty()) {
    return std::vector<float>(embedding_dim, 0.0f);
  }
  return std::move(measured.embedding);
}


bool has_embedding_signal(const std::vector<float>& embedding) {
  for (float value : embedding) {
    if (std::abs(value) > 1e-6f) return true;
  }
  return false;
}

}  // namespace svp::audio::sherpa_diarization_internal
