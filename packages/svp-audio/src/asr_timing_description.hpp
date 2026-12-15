#pragma once

// How a package describes its word times: the timing fields of
// `asr_limitations`, the same in the transcript, the chunk provenance and the
// build report.

#include "svp/audio/asr_execution_boundary.hpp"
#include "svp/audio/word_boundary_conversion.hpp"

#include <nlohmann/json.hpp>

#include <string>

namespace svp::audio {

inline nlohmann::json asr_timing_fields(const AsrExecutionBoundary& boundary) {
  constexpr std::int64_t kMicrosecondsPerMillisecond = 1000;
  const bool every_chunk_aligned = boundary.alignment_status == "applied";
  const bool aligned =
      every_chunk_aligned || boundary.alignment_status == "partial";
  // order_spoken_word_timings
  const std::string minimum =
      std::to_string(kMinimumSpokenWordDurationUs / kMicrosecondsPerMillisecond) +
      " ms per word where the decoded chunk has room";
  return {
      {"timestamp_method",
       every_chunk_aligned
           ? "wav2vec2_espeak_ctc_forced_alignment_with_nle_boundary_rules"
           : (aligned
                  ? "wav2vec2_espeak_ctc_forced_alignment_with_nle_boundary_"
                    "rules_and_whisper_dtw_fallback"
                  : "whisper_cpp_dtw_token_onsets_with_vad_region_caps")},
      {"timestamp_precision",
       aligned ? "20ms_ctc_phone_frames_with_phonetic_boundary_rules"
               : "centisecond_dtw_onsets_with_vad_region_caps_and_t1_word_"
                 "ends"},
      {"timestamp_note",
       aligned
           ? "Word starts come from a wav2vec2 espeak phoneme CTC forced "
             "alignment over the Whisper transcript, converted to "
             "packed-word boundaries by phonetic transition rules. A word "
             "uses whisper.cpp DTW timing instead when the pronunciation "
             "lexicon cannot resolve it or the word before it, or when its "
             "alignment leaves it or the words around it no time. Those "
             "words are moved, only as far as needed, to keep every word in "
             "order between its aligned neighbours, with at least " +
                 minimum + "."
           : "Word starts use whisper.cpp DTW token onsets, capped by t0 "
             "within a VAD speech region or by the VAD region onset across "
             "a speech gap; invalid DTW onsets fall back to t0/t1. Word "
             "ends use decoder token t1, clamped to the next word onset "
             "and converted from centiseconds to integer microseconds. "
             "Words the decoder timed out of order or gave no duration are "
             "moved, only as far as needed, to keep every word in order "
             "with at least " +
                 minimum + "."},
      {"alignment_model_id", boundary.alignment_model_id},
      {"alignment_status", boundary.alignment_status},
  };
}

}  // namespace svp::audio
