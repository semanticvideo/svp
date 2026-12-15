#include "types.hpp"

namespace svp::audio::sherpa_diarization_internal::word_assignment {

void keep_segment_speakers(
    const std::vector<AsrWord>& words,
    const SherpaDiarizationResult& diar_result,
    AssignmentState& state,
    std::size_t first_word,
    std::size_t last_word) {
  for (std::size_t i = first_word; i <= last_word && i < words.size(); ++i) {
    const SegmentOverlap spoken_in =
        best_segment_overlap_for_word(words[i], diar_result.segments);
    if (spoken_in.speaker < 0) continue;
    state.assignments[i] = speaker_id_for_index(spoken_in.speaker);
    state.segment_speaker_kept[i] = true;
  }
}

}  // namespace svp::audio::sherpa_diarization_internal::word_assignment
