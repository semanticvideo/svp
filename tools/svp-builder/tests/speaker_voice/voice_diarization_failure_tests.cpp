// Diarization at its boundary when a voice cannot be measured: it has not
// run, whichever way the extractor fails, wherever the windows were mapped,
// and whether it fails on a window or on the words after them. Too little
// clear speech is not a failure.

#include "audio_task_runtime.hpp"
#include "controlled_sherpa.hpp"
#include "embedding_test_package.hpp"
#include "speaker_voice/voice_failures.hpp"
#include "speaker_voice/voice_scenarios.hpp"
#include "speaker_voice/voice_staging.hpp"

#include "svp/audio/diarization_boundary.hpp"
#include "svp/audio/sherpa_diarization.hpp"
#include "svp/models/reference_processor_model_ids.hpp"

#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace svp::builder::test;
using svp::audio::DiarizationExecutionBoundary;
using svp::audio::DiarizationStatus;
using svp::audio::DiarizationWindowDispatch;
using svp::audio::tasks::test::dispatch_windows_as_tasks;
using svp::audio::tasks::test::TaskRuntime;
using svp::audio::test::ControlledSherpa;
using svp::audio::test::together;
using svp::validation::test::require;

constexpr auto kDimension = static_cast<std::int32_t>(svp::audio::kVoiceEmbeddingDimension);

// A recording, and the library file its window tasks identify.
class Recording {
 public:
  explicit Recording(const std::vector<LevelRun>& audio) : staging_("no-voice") {
    staging_.write_audio(kAnalysisRef, audio);
    std::ofstream(library()) << "the controlled library";
    for (const LevelRun& run : audio) samples_ += run.samples;
  }

  [[nodiscard]] fs::path library() const { return staging_.scratch() / "library"; }

  // `on_worker`: whose rules a window that cannot be mapped follows.
  [[nodiscard]] TaskRuntime runtime(bool on_worker) const {
    return {staging_.model_cache(), staging_.scratch(), !on_worker};
  }

  [[nodiscard]] DiarizationExecutionBoundary diarize(
      bool allow_fallback, const DiarizationWindowDispatch& dispatch = {},
      const std::vector<svp::audio::AsrWord>& words = first_word()) const {
    return svp::audio::execute_diarization_boundary(
        svp::audio::build_diarization_boundary(true, true, true, true, sample_time_us(samples_)),
        staging_.dir(), staging_.model_cache(), {.segmentation = 1, .embedding = 1},
        allow_fallback, false, words, {}, dispatch);
  }

  // The words compared again with the voices of a finished diarization.
  [[nodiscard]] std::vector<std::string> replay(
      const DiarizationExecutionBoundary& diarized) const {
    return svp::audio::replay_word_speaker_assignments(
        wav(), staging_.model_cache() / svp::models::kSherpaOnnxDiarizationModelId,
        {.segmentation = 1, .embedding = 1}, first_word(), diarized.raw_diar_result);
  }

  [[nodiscard]] fs::path wav() const { return staging_.dir() / kAnalysisRef; }
  [[nodiscard]] static std::vector<svp::audio::AsrWord> first_word() {
    return {word_at(0, kSecond)};
  }

 private:
  VoiceStaging staging_;
  std::int64_t samples_ = 0;
};

std::vector<LevelRun> two_speakers() {
  return {{2 * kLongSpeech, kLevelOne}, {2 * kLongSpeech, kLevelTwo}};
}

void require_not_run(const DiarizationExecutionBoundary& boundary, bool allow_fallback,
                     const std::string& what) {
  require(!boundary.blockers.empty(), what + ": the cause is recorded");
  require(boundary.raw_diar_result.segments.empty() && boundary.word_speaker_assignments.empty(),
          what + ": no diarization result is kept");
  if (allow_fallback) {
    require(boundary.diarization_status == DiarizationStatus::fallback_one_speaker &&
                boundary.speaker_count == 1 && boundary.speaker_segments.size() == 1,
            what + ": the one speaker is a declared fallback");
  } else {
    require(boundary.diarization_status == DiarizationStatus::unavailable &&
                boundary.speaker_count == 0 && boundary.speaker_segments.empty(),
            what + ": diarization is unavailable and names nobody");
  }
}

void test_without_a_working_extractor_diarization_has_not_run() {
  const Recording recording(two_speakers());
  for (const VoiceFailure& failure : voice_failures()) {
    for (const bool allow_fallback : {false, true}) {
      const std::string what = failure.name + (allow_fallback ? " with" : " without") + " fallback";
      ControlledSherpa sherpa(kDimension, recording.library());
      TaskRuntime coordinator = recording.runtime(false);
      std::size_t tasks_run = 0;
      failure.apply(sherpa);
      const DiarizationExecutionBoundary local = recording.diarize(allow_fallback);
      const DiarizationExecutionBoundary dispatched =
          recording.diarize(allow_fallback, dispatch_windows_as_tasks(coordinator, tasks_run));
      require_not_run(local, allow_fallback, what);
      require_not_run(dispatched, allow_fallback, what + ", dispatched");
      require(dispatched.blockers == local.blockers, what + ": the same cause either way");
    }
  }
}

// One failed measurement is enough: the speaker it belongs to is unknown.
void test_one_voice_that_fails_is_a_failure() {
  const Recording recording({{2 * kLongSpeech, kLevelOne},
                             {2 * kLongSpeech, kLevelTwo},
                             {2 * kLongSpeech, together(kLevelOne, kLevelThree)}});
  // Level two alone; and level three, which is only ever heard under level one.
  for (const std::int16_t level : {kLevelTwo, together(kLevelOne, kLevelThree)}) {
    ControlledSherpa sherpa(kDimension, recording.library());
    sherpa.extractor_fails_on = level;
    require_not_run(recording.diarize(false), false, "level " + std::to_string(level));
  }
}

// A window a worker's extractor fails on is that worker's failure, not the
// recording's: the task fails there, and the window is measured elsewhere.
void test_a_window_one_mac_cannot_measure_is_measured_on_another() {
  const Recording recording(two_speakers());
  ControlledSherpa sherpa(kDimension, recording.library());
  const DiarizationExecutionBoundary local = recording.diarize(false);
  require(local.diarization_status == DiarizationStatus::ran && local.speaker_count == 2,
          "the two speakers are told apart");

  std::size_t tasks_run = 0;
  // Breaks the extractor for the tasks only.
  const auto broken_while_dispatched = [&](TaskRuntime& runtime) -> DiarizationWindowDispatch {
    return [&sherpa, inner = dispatch_windows_as_tasks(runtime, tasks_run)](
               const auto& work, const auto& on_progress) {
      sherpa.extractor_returns = false;
      const struct Repair {
        ControlledSherpa& sherpa;
        ~Repair() { sherpa.extractor_returns = true; }
      } repair{sherpa};
      return inner(work, on_progress);
    };
  };

  TaskRuntime worker = recording.runtime(true);
  bool task_failed = false;
  try {
    (void)recording.diarize(false, broken_while_dispatched(worker));
  } catch (const std::exception&) {
    task_failed = true;
  }
  require(task_failed && tasks_run == 0, "the worker's task fails, so another Mac gets the window");

  TaskRuntime coordinator = recording.runtime(false);
  const DiarizationExecutionBoundary repaired =
      recording.diarize(false, broken_while_dispatched(coordinator));
  require(tasks_run == 0, "no task mapped the window");
  require(repaired.diarization_status == DiarizationStatus::ran && repaired.blockers.empty() &&
              svp::audio::diarization_execution_boundary_to_json(repaired) ==
                  svp::audio::diarization_execution_boundary_to_json(local),
          "the window measured here gives the local result");
}

// `inner`'s windows, with `after` happening before they are used.
DiarizationWindowDispatch then(DiarizationWindowDispatch inner, std::function<void()> after) {
  return [inner = std::move(inner), after = std::move(after)](const auto& work,
                                                              const auto& on_progress) {
    auto maps = inner(work, on_progress);
    after();
    return maps;
  };
}

// Every window has its voices, and then the words cannot be compared with
// them on this Mac.
void test_words_that_cannot_be_compared_are_a_failure() {
  struct Cause {
    std::string name;
    std::function<void(ControlledSherpa&, const Recording&)> apply;
  };
  const std::vector<Cause> causes = {
      {"no vector for the words",
       [](ControlledSherpa& sherpa, const Recording&) { sherpa.extractor_returns = false; }},
      {"audio that cannot be read back",
       [](ControlledSherpa&, const Recording& recording) { fs::remove(recording.wav()); }}};
  for (const Cause& cause : causes) {
    for (const bool allow_fallback : {false, true}) {
      const Recording recording(two_speakers());
      ControlledSherpa sherpa(kDimension, recording.library());
      TaskRuntime worker = recording.runtime(true);
      std::size_t tasks_run = 0;
      const auto boundary = recording.diarize(
          allow_fallback, then(dispatch_windows_as_tasks(worker, tasks_run),
                               [&] { cause.apply(sherpa, recording); }));
      require(tasks_run == 1, cause.name + ": the window was mapped by a task");
      require_not_run(boundary, allow_fallback,
                      cause.name + (allow_fallback ? " with" : " without") + " fallback");
    }
  }
}

// One word the extractor fails on is enough, whatever the others give.
void test_one_word_that_fails_is_a_failure() {
  const Recording recording({{2 * kLongSpeech, kLevelOne},
                             {2 * kLongSpeech, kLevelTwo},
                             {kLongSpeech, 0},
                             {kLongSpeech, kLevelThree}});
  ControlledSherpa sherpa(kDimension, recording.library());
  TaskRuntime worker = recording.runtime(true);
  std::size_t tasks_run = 0;
  constexpr std::int64_t kThirdStart = 5 * kLongSpeech;
  const auto boundary = recording.diarize(
      false,
      then(dispatch_windows_as_tasks(worker, tasks_run),
           [&] { sherpa.extractor_fails_on = kLevelThree; }),
      {word_at(0, kSecond), word_at(kThirdStart + kSecond / 2, kThirdStart + kSecond)});
  require_not_run(boundary, false, "one failing word");
}

// A word with too little audio to measure is skipped: here one that starts
// after the recording ends.
void test_a_word_with_too_little_speech_is_skipped() {
  const Recording recording(two_speakers());
  const ControlledSherpa sherpa(kDimension);
  const std::int64_t end = 4 * kLongSpeech;
  const auto boundary =
      recording.diarize(false, {}, {word_at(0, kSecond), word_at(end + kSecond, end + 2 * kSecond)});
  require(boundary.diarization_status == DiarizationStatus::ran && boundary.blockers.empty() &&
              boundary.word_speaker_assignments.size() == 2,
          "the other words are still compared");
}

void test_replay_says_why_it_cannot_compare_the_words() {
  const Recording recording(two_speakers());
  ControlledSherpa sherpa(kDimension);
  const DiarizationExecutionBoundary diarized = recording.diarize(false);
  require(recording.replay(diarized) == diarized.word_speaker_assignments,
          "the replay gives the words the same speakers");
  const auto require_failure = [&](const std::string& what) {
    std::string cause;
    try {
      (void)recording.replay(diarized);
    } catch (const std::runtime_error& error) {
      cause = error.what();
    }
    require(!cause.empty(), "a replay over " + what + " fails with its cause");
  };
  sherpa.extractor_returns = false;
  require_failure("an extractor that returns no vector");
  sherpa.extractor_loads = false;
  require_failure("an extractor that does not load");
  sherpa.extractor_loads = sherpa.extractor_returns = true;
  fs::remove(recording.wav());
  require_failure("audio that cannot be read");
}

void test_too_little_clear_speech_is_no_failure() {
  ControlledSherpa sherpa(kDimension);
  const Recording together_throughout({{3 * kLongSpeech, together(kLevelOne, kLevelTwo)}});
  for (const bool allow_fallback : {false, true}) {
    const auto boundary = together_throughout.diarize(allow_fallback);
    require(boundary.diarization_status == DiarizationStatus::ran && boundary.blockers.empty() &&
                boundary.speaker_count == 1,
            "nobody is ever heard alone, and diarization ran");
  }
  const auto boundary = Recording({{2 * kLongSpeech, kLevelOne},
                                   {kLongSpeech, 0},
                                   {kVoicePolicy.min_selected_speech_samples / 2, kLevelTwo},
                                   {kLongSpeech, 0}})
                            .diarize(false);
  require(boundary.diarization_status == DiarizationStatus::ran && boundary.blockers.empty(),
          "a word too short to measure is no failure");
}

}  // namespace

int main() {
  try {
    test_without_a_working_extractor_diarization_has_not_run();
    test_one_voice_that_fails_is_a_failure();
    test_a_window_one_mac_cannot_measure_is_measured_on_another();
    test_words_that_cannot_be_compared_are_a_failure();
    test_one_word_that_fails_is_a_failure();
    test_a_word_with_too_little_speech_is_skipped();
    test_replay_says_why_it_cannot_compare_the_words();
    test_too_little_clear_speech_is_no_failure();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
