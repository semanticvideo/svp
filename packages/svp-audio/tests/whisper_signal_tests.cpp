#include "audio_test_support.hpp"

#include "svp/audio/word_boundary_conversion.hpp"

void test_whisper_runtime_available_reports_honestly() {
  const bool available = svp::audio::is_whisper_runtime_available();
#if defined(SVP_AUDIO_WHISPER_CPP_AVAILABLE)
  assert(available);
#else
  assert(!available);
#endif
}

void test_whisper_inference_blocks_when_model_dir_missing() {
  const std::filesystem::path fake_dir =
      std::filesystem::temp_directory_path() / "svp-whisper-fake-model";
  std::filesystem::remove_all(fake_dir);
  std::filesystem::create_directories(fake_dir);

  const std::filesystem::path fake_wav = fake_dir / "test.wav";
  {
    std::ofstream output(fake_wav, std::ios::binary);
    write_u32_le(output, 0x46464952);
    write_u32_le(output, 36 + 16000 * 2);
    output.write("WAVE", 4);
    output.write("fmt ", 4);
    write_u32_le(output, 16);
    write_u16_le(output, 1);
    write_u16_le(output, 1);
    write_u32_le(output, 16000);
    write_u32_le(output, 32000);
    write_u16_le(output, 2);
    write_u16_le(output, 16);
    output.write("data", 4);
    write_u32_le(output, 16000 * 2);
    for (int i = 0; i < 16000; ++i) {
      write_u16_le(output, 0);
    }
  }

  const svp::audio::WhisperInferenceResult result =
      svp::audio::run_whisper_inference(
          fake_wav, fake_dir, fake_dir / "vad_model", "test_chunk", 0,
          1000000,
          svp::audio::whisper_runtime_threads(audio_test_thread_plan()));

  assert(!result.ran);
  assert(!result.blockers.empty());

  std::filesystem::remove_all(fake_dir);
}

namespace {

using svp::audio::SpokenWordTiming;
using svp::audio::WordInterval;
using svp::audio::WordTimingEvidence;

// A decode window and word times on one coarse step, far from the shortest
// duration a word can be given.
constexpr std::int64_t kStepUs = 50 * svp::audio::kMinimumSpokenWordDurationUs;
constexpr std::int64_t kWindowEndUs = 10 * kStepUs;

WordInterval steps(std::int64_t start, std::int64_t end) {
  return {start * kStepUs, end * kStepUs};
}

// A word only the decoder timed.
WordTimingEvidence decoded(std::int64_t start, std::int64_t end) {
  return {.decoder = steps(start, end), .resumed_start_us = {}, .aligned = {}};
}

// A word the aligner timed; the decoder put it elsewhere.
WordTimingEvidence aligned(std::int64_t start, std::int64_t end,
                           std::int64_t decoder_start = 0) {
  return {.decoder = steps(decoder_start, decoder_start + 1),
          .resumed_start_us = {},
          .aligned = steps(start, end)};
}

// Orders the words and checks what holds for every evidence: one positive
// interval per word, in order, inside the window, and an alignment that
// stands keeps its start.
std::vector<SpokenWordTiming> ordered(
    const std::vector<WordTimingEvidence>& words) {
  const std::vector<SpokenWordTiming> timings =
      svp::audio::order_spoken_word_timings(words, 0, kWindowEndUs);
  assert(timings.size() == words.size());
  std::int64_t previous_end_us = 0;
  for (std::size_t i = 0; i < timings.size(); ++i) {
    const WordInterval& interval = timings[i].interval;
    assert(interval.start_us >= previous_end_us);
    assert(interval.end_us - interval.start_us >=
           svp::audio::kMinimumSpokenWordDurationUs);
    assert(!timings[i].aligned ||
           interval.start_us == words[i].aligned->start_us);
    previous_end_us = interval.end_us;
  }
  assert(previous_end_us <= kWindowEndUs);
  return timings;
}

}  // namespace

void test_spoken_word_order_keeps_times_that_agree() {
  const auto timings =
      ordered({decoded(0, 1), aligned(1, 3), aligned(3, 4), decoded(5, 6)});
  assert(timings[0].interval == steps(0, 1));
  assert(timings[1].interval == steps(1, 3) && timings[1].aligned);
  assert(timings[2].interval == steps(3, 4) && timings[2].aligned);
  assert(timings[3].interval == steps(5, 6));
}

void test_spoken_word_order_moves_decoder_words_around_aligned_words() {
  // The first word, the last word, and a run of words in the middle.
  const auto first = ordered({decoded(4, 5), aligned(2, 3), aligned(3, 4)});
  assert(first[1].interval == steps(2, 3) && first[1].aligned);
  assert(first[0].interval.end_us == first[1].interval.start_us);

  // The last word's alignment has no duration, and its decoder time precedes
  // the first word.
  const auto last = ordered({aligned(4, 5), aligned(7, 7, 3)});
  assert(last[0].aligned && last[0].interval.start_us == steps(4, 5).start_us);
  assert(!last[1].aligned);

  const auto middle = ordered(
      {aligned(1, 2), decoded(6, 7), decoded(6, 6), decoded(0, 1), aligned(4, 5)});
  assert(middle[0].interval == steps(1, 2) && middle[0].aligned);
  assert(middle[4].interval == steps(4, 5) && middle[4].aligned);
}

void test_spoken_word_order_sets_aside_an_alignment_without_time() {
  // The middle word's alignment starts past its successor, or past its end.
  const auto past_successor = ordered({aligned(1, 2), aligned(6, 7, 3), decoded(5, 6)});
  assert(past_successor[0].aligned && !past_successor[1].aligned);
  assert(past_successor[1].interval == steps(3, 4));
  assert(past_successor[2].interval == steps(5, 6));
  const auto past_its_end = ordered({aligned(1, 2), aligned(4, 4, 3), decoded(5, 6)});
  assert(!past_its_end[1].aligned && past_its_end[1].interval == steps(3, 4));
}

void test_spoken_word_order_moves_a_set_aside_word_not_the_aligned_one_before() {
  // A set-aside word between the first and the last never costs the first its
  // alignment: not by its empty alignment, which precedes the first word...
  const auto empty = ordered({aligned(5, 6, 1), aligned(4, 4, 6), decoded(7, 8)});
  assert(empty[0].aligned && empty[0].interval == steps(5, 6));
  assert(!empty[1].aligned && empty[1].interval == steps(6, 7));
  assert(empty[2].interval == steps(7, 8));

  // ...and not by its decoder start, which also precedes the first word, when
  // its alignment passes the last word.
  const auto passed = ordered({aligned(4, 6, 1), aligned(8, 9, 3), decoded(7, 8)});
  assert(passed[0].aligned && passed[0].interval.start_us == steps(4, 6).start_us);
  assert(!passed[1].aligned);
  assert(passed[2].interval == steps(7, 8));

  // Two in a row are both skipped; the word after them still counts.
  const auto skipped =
      ordered({aligned(4, 6, 1), aligned(8, 9, 3), aligned(5, 5, 2), decoded(7, 8)});
  assert(skipped[0].aligned && skipped[0].interval.start_us == steps(4, 6).start_us);
  assert(!skipped[1].aligned && !skipped[2].aligned);
  assert(skipped[3].interval == steps(7, 8));
  const auto counted =
      ordered({aligned(4, 6, 1), aligned(8, 9, 5), aligned(5, 5, 6), decoded(3, 4)});
  assert(!counted[0].aligned && counted[0].interval.start_us == steps(1, 2).start_us);
}

void test_spoken_word_order_times_words_the_decoder_collapsed() {
  // All at one instant, at either end of the window and inside it.
  for (const std::int64_t at : {0, 5, 10}) {
    ordered({decoded(at, at), decoded(at, at), decoded(at, at)});
  }
  // A collapsed word takes time only from the word it collapsed onto.
  const auto timings = ordered({decoded(1, 2), decoded(4, 4), decoded(4, 6), decoded(6, 7)});
  assert(timings[0].interval == steps(1, 2));
  assert(timings[2].interval.end_us == steps(4, 6).end_us);
  assert(timings[3].interval == steps(6, 7));
}

void test_spoken_word_order_holds_for_every_small_pattern() {
  // Every mix of aligned and decoder words over every order of four starts.
  constexpr std::size_t kWords = 4;
  constexpr std::size_t kStarts = 4;
  constexpr std::size_t kChoices = 2 * kStarts;
  for (std::size_t pattern = 0; pattern < kChoices * kChoices * kChoices * kChoices;
       ++pattern) {
    std::vector<WordTimingEvidence> words;
    for (std::size_t word = 0, rest = pattern; word < kWords;
         ++word, rest /= kChoices) {
      const auto start = static_cast<std::int64_t>(rest % kChoices / 2);
      words.push_back(rest % 2 == 0 ? decoded(start, start + 1)
                                    : aligned(start, start + 1, start));
    }
    ordered(words);
  }
}

void test_spoken_word_order_rejects_a_window_without_room() {
  bool rejected = false;
  try {
    (void)svp::audio::order_spoken_word_timings({decoded(0, 1), decoded(1, 2)}, 0, 1);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  assert(rejected);
}
