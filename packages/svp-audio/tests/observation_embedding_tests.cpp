// What diarization and voice evidence feed the speaker extractor: diarization
// repeats the samples overlapping segments share, as every diarization
// decision is tuned on that input; a voice observation never takes a sample
// twice (RC2 Section 16.2.8, voice observation rule 3).

#include "controlled_sherpa.hpp"
#include "sherpa_diarization/observation_embedding.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

namespace {

using namespace svp::audio;
using namespace svp::audio::sherpa_diarization_internal;
using svp::audio::test::ControlledSherpa;

constexpr std::int32_t kDimension = 8;
constexpr float kRate = static_cast<float>(kDiarizationSampleRate);
// Not a multiple of any bound, so an off-by-one slice shows.
constexpr std::size_t kSampleBase = 48'000;

// Every sample names its own position.
std::vector<float> numbered_samples(std::size_t count) {
  std::vector<float> samples(count);
  for (std::size_t index = 0; index < count; ++index) samples[index] = static_cast<float>(index + 1);
  return samples;
}

SherpaDiarizationSegment segment(std::int64_t start_sample, std::int64_t end_sample) {
  return {static_cast<float>(start_sample) / kRate, static_cast<float>(end_sample) / kRate, 0};
}

std::vector<float> samples_of(const std::vector<float>& samples,
                              const std::vector<DiarizationSampleRange>& ranges) {
  std::vector<float> selected;
  for (const DiarizationSampleRange& range : ranges) {
    selected.insert(selected.end(), samples.begin() + (range.start - kSampleBase),
                    samples.begin() + (range.end - kSampleBase));
  }
  return selected;
}

void test_overlapping_segments() {
  const std::vector<float> samples = numbered_samples(kDiarizationSampleRate * 4);
  constexpr std::int64_t base = kSampleBase;
  const std::vector<SherpaDiarizationSegment> segments{
      segment(base - 16'000, base + 16'000),   // clamped to the first sample
      segment(base + 8'000, base + 24'000),    // half of it repeated
      segment(base + 24'000, base + 25'000),   // shorter than a slice may be
      segment(base + 32'000, base + 80'000)};  // clamped to the last sample
  const std::vector<DiarizationSampleRange> repeated{
      {base, base + 16'000}, {base + 8'000, base + 24'000}, {base + 32'000, base + 64'000}};
  const std::vector<DiarizationSampleRange> once{{base, base + 24'000},
                                                 {base + 32'000, base + 64'000}};

  ControlledSherpa sherpa(kDimension);
  const std::vector<float> diarization =
      compute_bounded_speaker_embedding(get_api(), &sherpa, kDimension, samples, base, segments);
  assert(sherpa.extractor_inputs.size() == 1);
  assert(sherpa.extractor_inputs.front() == samples_of(samples, repeated));

  sherpa.extractor_inputs.clear();
  const ObservationEmbedding observation =
      embed_observation(get_api(), &sherpa, kDimension, samples, base, segments);
  assert(observation.diarization == diarization);
  assert(sherpa.extractor_inputs.size() == 2);
  assert(sherpa.extractor_inputs[0] == samples_of(samples, repeated));
  assert(sherpa.extractor_inputs[1] == samples_of(samples, once));
  assert(observation.voice.sample_ranges == once);
  assert(observation.voice.status == DiarizationEmbeddingStatus::embedded);
}

// Repeats count toward diarization's budget, never toward the voice one.
void test_budget_with_overlap() {
  constexpr std::int64_t base = kSampleBase;
  constexpr std::int64_t budget = kMaxSpeakerEmbeddingSamples;
  const std::vector<float> samples = numbered_samples(2 * budget);
  const std::vector<SherpaDiarizationSegment> segments{segment(base, base + budget / 2),
                                                       segment(base, base + budget)};
  ControlledSherpa sherpa(kDimension);
  const ObservationEmbedding observation =
      embed_observation(get_api(), &sherpa, kDimension, samples, base, segments);
  assert(sherpa.extractor_inputs[0] ==
         samples_of(samples, {{base, base + budget / 2}, {base, base + budget / 2}}));
  const std::vector<DiarizationSampleRange> once{{base, base + budget}};
  assert(observation.voice.sample_ranges == once);
}

void test_distinct_segments_run_once() {
  constexpr std::int64_t base = kSampleBase;
  const std::vector<float> samples = numbered_samples(kDiarizationSampleRate * 2);
  ControlledSherpa sherpa(kDimension);
  const ObservationEmbedding observation = embed_observation(
      get_api(), &sherpa, kDimension, samples, base,
      {segment(base, base + 8'000), segment(base + 16'000, base + 24'000)});
  assert(sherpa.extractor_inputs.size() == 1);
  assert(observation.voice.embedding == observation.diarization);
}

void test_too_little_speech() {
  constexpr std::int64_t base = kSampleBase;
  const std::vector<float> samples = numbered_samples(kDiarizationSampleRate);
  ControlledSherpa sherpa(kDimension);
  const ObservationEmbedding observation =
      embed_observation(get_api(), &sherpa, kDimension, samples, base,
                        {segment(base, base + kMinSpeakerEmbeddingSamples / 2)});
  assert(sherpa.extractor_inputs.empty());
  assert(observation.diarization == std::vector<float>(kDimension, 0.0f));
  assert(observation.voice.status == DiarizationEmbeddingStatus::below_minimum);
  assert(observation.voice.sample_ranges.empty());
  assert(observation.voice.embedding.empty());
}

}  // namespace

int main() {
  test_overlapping_segments();
  test_budget_with_overlap();
  test_distinct_segments_run_once();
  test_too_little_speech();
  return 0;
}
