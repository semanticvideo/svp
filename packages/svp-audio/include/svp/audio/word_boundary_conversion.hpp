#pragma once

#include "svp/audio/ctc_forced_aligner.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace svp::audio {

// One acoustically aligned word interval before convention conversion.
struct AlignedWordSpan {
  double start_seconds = 0.0;
  double end_seconds = 0.0;
};

// Converts acoustic word intervals into NLE-convention word starts.
//
// NLE word intervals are packed nearly contiguously: each boundary sits
// inside the acoustic transition between adjacent words rather than at the
// strict acoustic onset. The rules below were validated against a
// Premiere Pro reference on both Kaldi and wav2vec2 alignments:
//
// Each word is decided in this order:
//
//   span opens on a real pause   -> last quiet-to-loud resumption inside the
//                                   span (a word cannot contain a silence)
//   gap >= 600ms                 -> end of the final quiet run before the
//                                   word (preserves real silences)
//   measurable valley dip        -> first stretch of the valley, or a
//                                   lead-in ahead of the rise
//   50ms <= gap                  -> 35% of the gap from prev_end
//   gap < 50ms                   -> phone-aware rules using the first phone
//                                   of this word (f) and the last phone of
//                                   the previous (l):
//     f is a plosive/nasal longer than 80ms:
//         l is a vowel shorter than 70ms -> midpoint(l.start, word.start)
//         otherwise                      -> midpoint(f.start, f.end)
//     f is a vowel longer than 200ms     -> midpoint(f.start, f.end)
//     l is a vowel different from f      -> midpoint(l.start, word.start)
//     otherwise                          -> midpoint(prev.end, word.start)
//
// phone_spans and tokens must come from the same CtcForcedAligner::align
// call; tokens[i].word_index groups spans into words. samples must be the
// same 16 kHz mono audio that was aligned. decoder_end_seconds carries
// each word's decoder-declared interval end (whisper token timing) so a
// resumption snap cannot chase a rise that belongs to the next word;
// entries <= 0 mean unknown and fall back to the aligned span end.
// Returns one start per word.
[[nodiscard]] std::vector<double> convert_aligned_word_starts(
    const std::vector<AlignedWordSpan>& words,
    const std::vector<CtcPhoneSpan>& phone_spans,
    const std::vector<CtcAlignmentToken>& tokens,
    const std::vector<float>& samples,
    const std::vector<double>& decoder_end_seconds);

// Returns each word's start moved to the last quiet-to-loud resumption edge
// inside its own interval when the interval opens on a real pause — the
// trellis (or whisper DTW) may smear a word's span across a silence, and a
// single word can never contain a genuine pause. Intervals without a leading
// silence, and intervals whose head is clearly voiced, are returned
// unchanged. samples must be the same 16 kHz mono audio.
[[nodiscard]] std::vector<double> snap_word_starts_to_resumptions(
    const std::vector<AlignedWordSpan>& words,
    const std::vector<float>& samples);

// A word's interval on the decoded slice's clock.
struct WordInterval {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;

  bool operator==(const WordInterval&) const = default;
};

// The shortest interval a spoken word is given when its evidence leaves it
// none: one step of whisper.cpp's timestamp clock (a centisecond), the
// shortest interval the decoder itself can express. Words share the window
// evenly when it has no room for one step each.
inline constexpr std::int64_t kMinimumSpokenWordDurationUs = 10'000;

// What is known about when one decoded word was spoken.
struct WordTimingEvidence {
  // The decoder's interval, which may be empty, reversed or out of order.
  WordInterval decoder;
  // The decoder's start moved out of a silence inside the decoder interval
  // (snap_word_starts_to_resumptions); ignored outside that interval.
  std::optional<std::int64_t> resumed_start_us;
  // The aligned interval, its start in the NLE convention
  // (convert_aligned_word_starts); nullopt when the aligner cannot time the
  // word.
  std::optional<WordInterval> aligned;
};

struct SpokenWordTiming {
  WordInterval interval;
  // The interval comes from phone alignment, not from the decoder.
  bool aligned = false;
};

// Decides every word's interval in [window_start_us, window_end_us). Words
// keep their decoded (reading) order and none is dropped: every interval is
// positive, starts increase strictly, and a word ends by its successor's
// start.
//
// Only words that contradict each other move. An alignment is better evidence
// than a decoder time, so aligned words stay where they are and the decoder's
// words move: by the least total amount that fits them between the aligned
// words around them, each with at least kMinimumSpokenWordDurationUs.
// An alignment is set aside for the decoder's time only when it leaves the
// word itself no time, because it starts at or past its end or the start of
// the next word that keeps its place, or leaves no room for the words around
// it. The next word that keeps its place is one whose alignment stands, or one
// only the decoder timed, at its decoder start. A word whose alignment is set
// aside is skipped: it moves to fit, so it never costs the word before it its
// alignment. Alignments are set aside next to a word the aligner cannot
// pronounce: it spreads that word's audio over the neighbours.
// Throws std::invalid_argument for a window shorter than one microsecond
// per word.
[[nodiscard]] std::vector<SpokenWordTiming> order_spoken_word_timings(
    const std::vector<WordTimingEvidence>& words, std::int64_t window_start_us,
    std::int64_t window_end_us);

}  // namespace svp::audio
