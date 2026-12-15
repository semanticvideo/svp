#pragma once

// The versioned voice sample policies of RC2 §16.2.8, shared by the voice
// producer and the validator so both read eligibility and evidence the same
// way. Model loading, WAV access and inference stay outside this target.

#include <cstdint>
#include <string_view>

namespace svp::audio::voice_selection {

// The pinned voice extractor (RC2 §5.10, contract sherpa_eres2net_pcm16k_v1)
// returns one identical non-content vector for every input shorter than this
// many samples, which a finite and nonzero check cannot detect. A selection
// policy must therefore never accept fewer selected samples than this.
inline constexpr std::int64_t kVoiceExtractorContentFloorSamples = 1'360;

// The PCM rate of the voice contract sherpa_eres2net_pcm16k_v1 (RC2 §5.10):
// 16 kHz mono. Every policy value below is in samples at this rate.
inline constexpr std::int64_t kVoiceContractSampleRateHz = 16'000;

// Bounds of a speaker voice sample selection policy (RC2 §16.2.8).
struct SpeakerVoiceSelectionPolicy {
  std::string_view id;
  // Fragments, and takes, shorter than this are never selected.
  std::int64_t min_span_samples = 0;
  // A speaker whose selection reaches this many samples is embedded;
  // otherwise it is insufficient_speech. Also the minimum of voice
  // observation rows.
  std::int64_t min_selected_speech_samples = 0;
  // The selection budget per speaker.
  std::int64_t max_file_samples = 0;
  // The most one window contributes in one selection pass.
  std::int64_t max_samples_per_window_visit = 0;
  // The accepted-window grid selection partitions on, anchored at analysis
  // sample zero.
  std::int64_t window_grid_samples = 0;
};

// Policy version 1, values from RC2 §16.2.8 at 16 kHz:
// - min_span_samples 1,600 (100 ms): keeps the extractor's existing fragment
//   floor.
// - min_selected_speech_samples 1,600 (100 ms): where the diarization
//   pipeline already computes a voice vector; above the extractor's content
//   floor (kVoiceExtractorContentFloorSamples).
// - max_file_samples 160,000 (10 s): the existing inference budget per
//   speaker.
// - max_samples_per_window_visit 80,000 (5 s): half the file budget, so a
//   speaker present in two or more accepted windows is never represented by
//   one window alone. A structural choice, not a measured one.
// - window_grid_samples 4,800,000 (300 s): the reference diarization
//   pipeline's accepted-window length, so selection windows are the windows
//   diarization accepted.
// Retuned values ship as a new policy version.
inline constexpr SpeakerVoiceSelectionPolicy kBoundedFinalSpeakerPcmV1{
    .id = "bounded_final_speaker_pcm_v1",
    .min_span_samples = 1'600,
    .min_selected_speech_samples = 1'600,
    .max_file_samples = 160'000,
    .max_samples_per_window_visit = 80'000,
    .window_grid_samples = 4'800'000,
};

// The selection identifier of voice observation records (RC2 §16.2.8 rule 6):
// the samples diarization chose for an observation. It applies the speaker
// policy's min_selected_speech_samples as its minimum and adds no other
// bound.
inline constexpr std::string_view kDiarizationObservationSamplesV1 =
    "diarization_observation_samples_v1";

enum class VoiceSelectionPolicyDefect {
  none,
  // A value is not positive.
  nonpositive_value,
  // min_span_samples > max_samples_per_window_visit.
  span_minimum_above_visit_cap,
  // max_samples_per_window_visit > max_file_samples.
  visit_cap_above_file_cap,
  // max_samples_per_window_visit > window_grid_samples.
  visit_cap_above_window_grid,
  // min_selected_speech_samples > max_file_samples.
  selected_minimum_above_file_cap,
  // min_selected_speech_samples < kVoiceExtractorContentFloorSamples.
  selected_minimum_below_extractor_floor,
};

// The bound ordering RC2 §16.2.8 requires of every policy version, plus the
// extractor content floor of RC2 §5.10.
[[nodiscard]] constexpr VoiceSelectionPolicyDefect check_voice_selection_policy(
    const SpeakerVoiceSelectionPolicy& policy) noexcept {
  if (policy.min_span_samples <= 0 || policy.min_selected_speech_samples <= 0 ||
      policy.max_file_samples <= 0 || policy.max_samples_per_window_visit <= 0 ||
      policy.window_grid_samples <= 0) {
    return VoiceSelectionPolicyDefect::nonpositive_value;
  }
  if (policy.min_span_samples > policy.max_samples_per_window_visit) {
    return VoiceSelectionPolicyDefect::span_minimum_above_visit_cap;
  }
  if (policy.max_samples_per_window_visit > policy.max_file_samples) {
    return VoiceSelectionPolicyDefect::visit_cap_above_file_cap;
  }
  if (policy.max_samples_per_window_visit > policy.window_grid_samples) {
    return VoiceSelectionPolicyDefect::visit_cap_above_window_grid;
  }
  if (policy.min_selected_speech_samples > policy.max_file_samples) {
    return VoiceSelectionPolicyDefect::selected_minimum_above_file_cap;
  }
  if (policy.min_selected_speech_samples < kVoiceExtractorContentFloorSamples) {
    return VoiceSelectionPolicyDefect::selected_minimum_below_extractor_floor;
  }
  return VoiceSelectionPolicyDefect::none;
}

static_assert(check_voice_selection_policy(kBoundedFinalSpeakerPcmV1) ==
                  VoiceSelectionPolicyDefect::none,
              "policy version 1 must satisfy the RC2 bound ordering and extractor floor");

}  // namespace svp::audio::voice_selection
