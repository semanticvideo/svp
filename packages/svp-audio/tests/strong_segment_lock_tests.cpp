#include "audio_test_support.hpp"
#include "../src/sherpa_diarization/word_assignment/types.hpp"

void test_strong_segment_lock_preserves_supported_group_decision() {
  using namespace svp::audio::sherpa_diarization_internal::word_assignment;
  svp::audio::AsrWord word;
  AssignmentState state;
  state.assignments = {"speaker_0002"};
  state.strong_segment_assignments = {0};
  state.group_decision_supported = {true};

  apply_strong_segment_locks({word}, state);

  assert(state.assignments[0] == "speaker_0002");
}

// The transcript's speaker note says more exactly when the lock applies to
// the words of that many speakers.
void test_speaker_note_follows_the_strong_segment_lock() {
  using namespace svp::audio::sherpa_diarization_internal::word_assignment;
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() / "svp-strong-segment-note-test";
  const auto locks = [](std::int32_t speakers) {
    svp::audio::SherpaDiarizationResult diarization;
    diarization.final_speaker_count = speakers;
    diarization.segments = {{0.0f, 2.0f, 0}};
    AssignmentState state;
    initialize_segment_assignments({{.text = "word", .start_us = 500000, .end_us = 1000000}},
                                   diarization, state);
    return state.strong_segment_assignments.front() == 0;
  };
  const auto note = [&](std::int32_t speakers) {
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    svp::audio::AsrExecutionBoundary boundary;
    boundary.asr_status = svp::audio::AsrStatus::ran;
    boundary.diarization_status = "ran";
    boundary.one_speaker_mode = false;
    boundary.speaker_count = static_cast<std::size_t>(speakers);
    boundary.reconciled_words = {{.text = "word", .start_us = 500000, .end_us = 1000000}};
    boundary.reconciled_word_count = 1;
    boundary.word_speaker_assignments = {"speaker_0001"};
    (void)svp::audio::write_transcript_artifacts(boundary, root);
    std::ifstream input(root / "transcript/transcript.json");
    return nlohmann::json::parse(input)["asr_limitations"]["speaker_note"].get<std::string>();
  };
  const std::string without_lock = note(2);
  assert(!locks(2));
  for (const std::int32_t speakers : {3, 4}) {
    assert(locks(speakers));
    assert(note(speakers).size() > without_lock.size() &&
           note(speakers).starts_with(without_lock));
  }
  std::filesystem::remove_all(root);
}
