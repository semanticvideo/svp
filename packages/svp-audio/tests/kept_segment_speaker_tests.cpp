// A word that keeps its segment's speaker, because the voice of its phrase
// cannot tell two speakers apart, still has that speaker in the final
// assignment: no later step moves it, from a WAV to the finished words.

#include "audio_test_support.hpp"
#include "controlled_sherpa.hpp"
#include "sherpa_diarization/word_assignment/types.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace svp::audio;
using namespace svp::audio::sherpa_diarization_internal;
using svp::audio::sherpa_diarization_internal::word_assignment::speaker_id_for_index;
using svp::audio::test::ControlledSherpa;

constexpr std::int32_t kDimension = 8;
// The levels the two speakers talk at, and a sound that is like neither.
constexpr std::int16_t kAnn = 1;
constexpr std::int16_t kBen = 2;
constexpr std::int16_t kNoise = 3;

struct Sound {
  double seconds = 0.0;
  std::int16_t level = 0;
};

struct Word {
  double start = 0.0;
  double end = 0.0;
  std::string text;
};

// Ann is heard alone first and Ben next, each for longer than their voice is
// learned from, so what follows decides nothing about how they sound.
constexpr double kAlone = 5.0;
constexpr double kStart = 2 * kAlone;

// Who each word ends up with. Times count from kStart; a segment is Ann's (0)
// or Ben's (1).
std::vector<int> speakers(const std::vector<Sound>& sounds,
                          const std::vector<SherpaDiarizationSegment>& segments,
                          const std::vector<Word>& spoken) {
  std::vector<std::int16_t> pcm;
  const auto play = [&](const Sound& sound) {
    pcm.insert(pcm.end(), static_cast<std::size_t>(sound.seconds * kDiarizationSampleRate),
               sound.level);
  };
  play({kAlone, kAnn});
  play({kAlone, kBen});
  for (const Sound& sound : sounds) play(sound);

  SherpaDiarizationResult diarization;
  diarization.final_speaker_count = 2;
  diarization.segments = {{0.0f, static_cast<float>(kAlone), 0},
                          {static_cast<float>(kAlone), static_cast<float>(kStart), 1}};
  for (SherpaDiarizationSegment segment : segments) {
    segment.start_sec += static_cast<float>(kStart);
    segment.end_sec += static_cast<float>(kStart);
    diarization.segments.push_back(segment);
  }
  std::vector<AsrWord> words;
  for (const Word& word : spoken) {
    words.push_back({.text = word.text,
                     .start_us = static_cast<std::int64_t>((kStart + word.start) * 1'000'000),
                     .end_us = static_cast<std::int64_t>((kStart + word.end) * 1'000'000)});
  }

  ControlledSherpa sherpa(kDimension);
  const fs::path wav = fs::temp_directory_path() / "svp-kept-segment-speaker-tests.wav";
  write_pcm_s16le_mono_wav(wav, pcm);
  const std::vector<std::string> assigned = assign_word_speakers_with_extractor(
      get_api(), &sherpa, kDimension, read_pcm_s16le_mono_wav_info(wav), words, diarization);
  fs::remove(wav);

  assert(assigned.size() == words.size());
  std::vector<int> result;
  for (const std::string& speaker : assigned) {
    result.push_back(speaker == speaker_id_for_index(0)   ? 0
                     : speaker == speaker_id_for_index(1) ? 1
                                                          : -1);
  }
  return result;
}

// One speaker's short answer, with the other talking right before and after.
void test_short_answer_between_the_other_speakers_words() {
  for (const auto& [around, answers] : {std::pair{0, 1}, std::pair{1, 0}}) {
    const std::int16_t other = around == 0 ? kAnn : kBen;
    const std::int16_t own = around == 0 ? kBen : kAnn;
    const std::vector<SherpaDiarizationSegment> segments = {
        {0.0f, 2.0f, around}, {2.0f, 2.6f, answers}, {2.6f, 5.0f, around}};
    // Half of the answer sounds like each of them.
    const std::vector<Sound> undecided = {{2.3, other}, {0.3, own}, {2.4, other}};
    const std::vector<Word> before = {{0.5, 0.9, "are"}, {1.0, 1.3, "you"}, {1.4, 1.8, "sure?"}};
    const std::vector<Word> after = {{2.8, 3.1, "then"}, {3.2, 3.5, "we"}, {3.6, 4.0, "go."}};
    for (const std::vector<Word>& answer :
         {std::vector<Word>{{2.15, 2.45, "yes."}},
          std::vector<Word>{{2.15, 2.3, "yes"}, {2.3, 2.45, "sure."}}}) {
      std::vector<Word> words = before;
      words.insert(words.end(), answer.begin(), answer.end());
      words.insert(words.end(), after.begin(), after.end());
      std::vector<int> expected(before.size(), around);
      expected.insert(expected.end(), answer.size(), answers);
      expected.insert(expected.end(), after.size(), around);
      assert(speakers(undecided, segments, words) == expected);

      // An answer that clearly sounds like the other speaker is theirs.
      assert(speakers({{5.0, other}}, segments, words) ==
             std::vector<int>(words.size(), around));
    }
  }
}

// Ben's segment starts while Ann still talks. The word she keeps shows that
// she is not just late to hand over.
void test_kept_word_before_a_later_handoff() {
  const std::vector<SherpaDiarizationSegment> segments = {
      {0.0f, 2.0f, 0}, {2.0f, 2.3f, 1}, {2.3f, 3.05f, 0}, {3.05f, 5.0f, 1}};
  const std::vector<Word> words = {{1.0, 1.4, "so"},   {1.5, 1.8, "then."}, {2.05, 2.25, "what."},
                                   {2.6, 2.9, "now."}, {3.2, 3.5, "we"},    {3.6, 3.9, "go."}};
  assert((speakers({{2.75, kAnn}, {2.25, kBen}}, segments, words) ==
          std::vector<int>{0, 0, 0, 0, 1, 1}));
  // Without it, the words up to Ben's own are his.
  const std::vector<SherpaDiarizationSegment> handed_over = {{0.0f, 2.0f, 0}, {2.0f, 5.0f, 1}};
  assert((speakers({{2.45, kAnn}, {2.55, kBen}}, handed_over,
                   {{1.0, 1.4, "so"}, {1.5, 1.8, "then."}, {2.05, 2.25, "what."},
                    {2.7, 2.9, "now."}, {3.2, 3.5, "we"}, {3.6, 3.9, "go."}}) ==
          std::vector<int>{0, 0, 1, 1, 1, 1}));
}

// Words nobody's segment is near cut the kept word off from the words that
// would show a change of speaker there.
void test_kept_word_between_words_of_nobody() {
  const std::vector<SherpaDiarizationSegment> segments = {
      {0.0f, 1.4f, 0}, {2.6f, 3.2f, 1}, {4.35f, 5.0f, 0}};
  const std::vector<Word> words = {{1.0, 1.3, "well"},
                                   {1.95, 2.05, "er"},
                                   {2.75, 3.05, "yes"},
                                   {3.75, 3.82, "er"},
                                   {4.4, 4.7, "right"}};
  const std::vector<int> assigned = speakers({{5.0, kNoise}}, segments, words);
  assert(assigned[0] == 0 && assigned[2] == 1 && assigned[4] == 0);
}

}  // namespace

int main() {
  test_short_answer_between_the_other_speakers_words();
  test_kept_word_before_a_later_handoff();
  test_kept_word_between_words_of_nobody();
  return 0;
}
