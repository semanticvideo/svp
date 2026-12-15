// What the speaker extractor is fed: word assignment repeats the samples
// overlapping segments share, as it is tuned on that input; an observation's
// voice never takes a sample twice (RC2 Section 16.2.8, voice observation
// rule 3).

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
  (void)compute_bounded_speaker_embedding(get_api(), &sherpa, kDimension, samples, base, segments);
  assert(sherpa.extractor_inputs.size() == 1);
  assert(sherpa.extractor_inputs.front() == samples_of(samples, repeated));

  sherpa.extractor_inputs.clear();
  const DiarizationObservationVoice voice =
      embed_observation(get_api(), &sherpa, kDimension, samples, base, segments);
  assert(sherpa.extractor_inputs.size() == 1);
  assert(sherpa.extractor_inputs.front() == samples_of(samples, once));
  assert(voice.sample_ranges == once);
  assert(voice.status == DiarizationEmbeddingStatus::embedded);
  assert(voice.embedding.size() == static_cast<std::size_t>(kDimension));
}

// Samples an earlier segment already gave do not count toward the budget.
void test_budget_with_overlap() {
  constexpr std::int64_t base = kSampleBase;
  constexpr std::int64_t budget = kMaxSpeakerEmbeddingSamples;
  const std::vector<float> samples = numbered_samples(2 * budget);
  const std::vector<SherpaDiarizationSegment> segments{segment(base, base + budget / 2),
                                                       segment(base, base + 2 * budget)};
  ControlledSherpa sherpa(kDimension);
  const DiarizationObservationVoice voice =
      embed_observation(get_api(), &sherpa, kDimension, samples, base, segments);
  const std::vector<DiarizationSampleRange> once{{base, base + budget}};
  assert(voice.sample_ranges == once);
  assert(sherpa.extractor_inputs.front() == samples_of(samples, once));
}

void test_no_usable_voice() {
  constexpr std::int64_t base = kSampleBase;
  const std::vector<float> samples = numbered_samples(kDiarizationSampleRate);
  ControlledSherpa sherpa(kDimension);
  for (const std::vector<SherpaDiarizationSegment>& speech :
       {std::vector<SherpaDiarizationSegment>{},
        std::vector<SherpaDiarizationSegment>{
            segment(base, base + kMinSpeakerEmbeddingSamples / 2)}}) {
    const DiarizationObservationVoice voice =
        embed_observation(get_api(), &sherpa, kDimension, samples, base, speech);
    assert(sherpa.extractor_inputs.empty());
    assert(voice.status == DiarizationEmbeddingStatus::below_minimum);
    assert(voice.sample_ranges.empty());
    assert(voice.embedding.empty());
  }

  sherpa.extractor_returns = false;
  const std::vector<DiarizationSampleRange> fed{{base, base + kDiarizationSampleRate}};
  const DiarizationObservationVoice voice =
      embed_observation(get_api(), &sherpa, kDimension, samples, base,
                        {segment(base, base + kDiarizationSampleRate)});
  assert(voice.status == DiarizationEmbeddingStatus::extractor_failed);
  assert(voice.sample_ranges == fed);
  assert(voice.embedding.empty());
}

}  // namespace

int main() {
  test_overlapping_segments();
  test_budget_with_overlap();
  test_no_usable_voice();
  return 0;
}
