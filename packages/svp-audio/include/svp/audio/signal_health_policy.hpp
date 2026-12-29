#pragma once

#include "svp/audio/loudness_meter.hpp"

#include <cstdint>
#include <string_view>

// The detector policy behind media/audio/signal_health*.json (SVP RC2
// Section 10.7). Every value here is normative: the spec table, the
// signal-health-summary schema, the summary's `detector_policy`, and the
// processor record all carry these exact numbers, so two builders report the
// same counts for the same audio. Changing one is a spec change.
namespace svp::audio::signal_health_policy {

inline constexpr std::string_view kPolicyVersion = "svp-signal-health-policy-v1";

// Signal health shares the 400 ms loudness and spectrum grid so the three
// layers join window by window without re-sampling.
inline constexpr std::int64_t kWindowDurationUs = kLoudnessWindowDurationUs;

// A sample is at or near full scale when its magnitude reaches this level.
// -0.01 dBFS sits below the largest positive sample of every integer format
// (16-bit 32767/32768 is -0.0003 dBFS), so a waveform pinned to either rail
// counts, and above the -0.1 dBTP and lower ceilings that limiters and
// delivery specs use, so audio limited to such a ceiling does not.
inline constexpr double kClipLevelDbfs = -0.01;

// A clipped run is at least this many consecutive samples of one channel at
// or near full scale. One or two such samples occur at the crest of
// legitimately peak-normalized audio; three in a row is the flat top that
// clipping leaves, and the run length clip meters conventionally count.
inline constexpr std::int64_t kClipMinimumRunSamples = 3;

// Clicks are found on the second difference e[n] = x[n] - 2x[n-1] + x[n-2] of
// each channel. It suppresses smooth, low-frequency program by the square of
// frequency and keeps a sample-to-sample jump at full height, so an impulsive
// discontinuity stands out from the material around it.
//
// One impulsive sample spreads over three consecutive e values. These guard
// samples on each side are left out of the candidate's background so the
// event's own energy does not mask it, detections within the guard of each
// other are one click, and a click within the guard of a clipped run is the
// run's corner, which the clipping observation already reports.
inline constexpr std::int64_t kClickGuardSamples = 3;

// The background is the RMS of e over this span on each side of the guard.
// One millisecond follows the program's local high-frequency activity, so a
// drum hit or consonant raises its own background and is not reported, while
// still holding at least 8 samples per side at 8 kHz.
inline constexpr std::int64_t kClickBackgroundSpanUs = 1000;

// A click is an e value at least this far above its background RMS. 20 dB
// (10x) is beyond any peak that Gaussian program noise reaches by chance
// (about 6 sigma over an hour of 48 kHz audio), so only a discontinuity that
// the neighbouring signal cannot explain passes.
inline constexpr double kClickThresholdDb = 20.0;

// The discontinuity must also reach this absolute level. It keeps a sample
// stepping out of digital silence (a background of zero) or dither-level
// noise from counting unless the step itself is large enough to hear.
inline constexpr double kClickMinimumLevelDbfs = -60.0;

// The edge spans at the very start and end of a stream whose sample peak the
// summary records. Fades shorter than about 10 ms are heard as a click, so
// signal inside this span means the stream starts or ends without a fade.
inline constexpr std::int64_t kEdgeDurationUs = 10000;

// Stored resolution of levels in dB: fine enough to tell a peak just below
// full scale from full scale itself.
inline constexpr double kLevelResolutionDb = 0.01;

// Stored resolution of DC offset (fraction of full scale) and correlation
// coefficients: one part per million, below the 16-bit quantization step.
inline constexpr double kRatioResolution = 0.000001;

}  // namespace svp::audio::signal_health_policy
