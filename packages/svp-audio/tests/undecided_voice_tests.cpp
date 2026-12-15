// Who gets a word when the voice of its phrase cannot tell two speakers apart:
// the speaker of the segment it lies in, whatever the word measures alone.

#include "controlled_sherpa.hpp"
#include "sherpa_diarization/word_assignment/types.hpp"

#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace svp::audio;
using namespace svp::audio::sherpa_diarization_internal;
using namespace svp::audio::sherpa_diarization_internal::word_assignment;
using svp::audio::test::ControlledSherpa;

constexpr std::int32_t kDimension = 8;
constexpr float kFullScale = 32768.0f;
// Speaker 0 and speaker 1, as the levels they talk at.
constexpr std::int16_t kFirst = 1;
constexpr std::int16_t kSecond = 2;

// A phrase of two words that share a boundary. With its padding it is heard
// from kPhraseStartUs to kPhraseEndUs, half of it on each side of kMiddleUs.
constexpr std::int64_t kWordUs = 300'000;
constexpr std::int64_t kMiddleUs = 1'300'000;
constexpr std::int64_t kPhraseStartUs = kMiddleUs - kWordUs - kUtteranceEmbeddingPaddingUs;
constexpr std::int64_t kPhraseEndUs = kMiddleUs + kWordUs + kUtteranceEmbeddingPaddingUs;
constexpr float kMiddleSec = static_cast<float>(kMiddleUs) / 1'000'000.0f;
constexpr float kRecordingSec = 3.0f;

AsrWord word(std::int64_t start_us, const std::string& text) {
  AsrWord spoken;
  spoken.text = text;
  spoken.start_us = start_us;
  spoken.end_us = start_us + kWordUs;
  return spoken;
}

// `before` talks in the first half of the phrase and `after` in the second.
std::vector<float> phrase(std::int16_t before, std::int16_t after) {
  const auto sample_at = [](std::int64_t time_us) {
    return static_cast<std::size_t>(time_us * kDiarizationSampleRate / 1'000'000);
  };
  std::vector<float> samples(static_cast<std::size_t>(kRecordingSec * kDiarizationSampleRate));
  for (std::size_t i = sample_at(kPhraseStartUs); i < sample_at(kPhraseEndUs); ++i) {
    samples[i] = static_cast<float>(i < sample_at(kMiddleUs) ? before : after) / kFullScale;
  }
  return samples;
}

// The speakers voice refinement leaves the phrase's two words with.
std::vector<std::string> refined(const std::vector<float>& samples,
                                 const std::vector<SherpaDiarizationSegment>& segments) {
  ControlledSherpa sherpa(kDimension);
  const std::vector<AsrWord> words{word(kMiddleUs - kWordUs, "one"), word(kMiddleUs, "two.")};
  SherpaDiarizationResult diarization;
  diarization.final_speaker_count = 2;
  diarization.segments = segments;
  AssignmentState state;
  for (const std::int16_t level : {kFirst, kSecond}) {
    std::vector<float> voice(kDimension, 0.0f);
    voice[static_cast<std::size_t>(level)] = 1.0f;
    state.fingerprints.push_back({.prototype = voice, .embedding_count = 1});
  }
  initialize_segment_assignments(words, diarization, state);
  refine_groups_by_embedding(get_api(), &sherpa, kDimension, samples, words, diarization, state);
  refine_word_local_assignments(get_api(), &sherpa, kDimension, samples, words, diarization,
                                state);
  return state.assignments;
}

const std::string kSpeaker0 = speaker_id_for_index(0);
const std::string kSpeaker1 = speaker_id_for_index(1);

void test_undecided_phrase_keeps_its_segment() {
  // The second word alone sounds like the other speaker.
  assert((refined(phrase(kFirst, kSecond), {{0.0f, kRecordingSec, 0}}) ==
          std::vector<std::string>{kSpeaker0, kSpeaker0}));
  assert((refined(phrase(kFirst, kSecond), {{0.0f, kRecordingSec, 1}}) ==
          std::vector<std::string>{kSpeaker1, kSpeaker1}));
}

void test_undecided_phrase_keeps_each_word_in_its_own_segment() {
  assert((refined(phrase(kSecond, kFirst),
                  {{0.0f, kMiddleSec, 0}, {kMiddleSec, kRecordingSec, 1}}) ==
          std::vector<std::string>{kSpeaker0, kSpeaker1}));
}

void test_word_outside_every_segment_goes_by_its_own_voice() {
  assert((refined(phrase(kFirst, kSecond), {{0.0f, kMiddleSec, 0}}) ==
          std::vector<std::string>{kSpeaker0, kSpeaker1}));
}

void test_clear_voice_still_overrides_the_segment() {
  assert((refined(phrase(kSecond, kSecond), {{0.0f, kRecordingSec, 0}}) ==
          std::vector<std::string>{kSpeaker1, kSpeaker1}));
}

}  // namespace

int main() {
  test_undecided_phrase_keeps_its_segment();
  test_undecided_phrase_keeps_each_word_in_its_own_segment();
  test_word_outside_every_segment_goes_by_its_own_voice();
  test_clear_voice_still_overrides_the_segment();
  return 0;
}
