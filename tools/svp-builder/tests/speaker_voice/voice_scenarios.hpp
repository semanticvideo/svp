#pragma once

// Staged transcripts the speaker voice tests share, one per diarization
// mode. Each speaker's audio has its own PCM level.

#include "speaker_voice/voice_staging.hpp"

#include "svp/audio/voice_selection/voice_selection_policy.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace svp::builder::test {

inline constexpr const svp::audio::voice_selection::SpeakerVoiceSelectionPolicy& kVoicePolicy =
    svp::audio::voice_selection::kBoundedFinalSpeakerPcmV1;
inline constexpr std::int64_t kSecond = svp::audio::voice_selection::kVoiceContractSampleRateHz;

inline constexpr std::string_view kSpeakerOne = "speaker_0001";
inline constexpr std::string_view kSpeakerTwo = "speaker_0002";
inline constexpr std::string_view kSpeakerThree = "speaker_0003";
inline constexpr std::int16_t kLevelOne = 1;
inline constexpr std::int16_t kLevelTwo = 2;
inline constexpr std::int16_t kLevelThree = 3;

// Long enough for a voice vector; and half the span minimum, so that every
// fragment of it is dropped (RC2 §16.2.8 policy step 2).
inline constexpr std::int64_t kLongSpeech = 2 * kSecond;
inline constexpr std::int64_t kShortSpeech = kVoicePolicy.min_span_samples / 2;
inline constexpr std::int64_t kAnalyzedSamples = 3 * kSecond;
// What the embedded observation of stage_diarized_voice was fed.
inline constexpr std::int64_t kObservationSamples = 10 * kVoicePolicy.min_selected_speech_samples;

// A word over [start, end) samples.
[[nodiscard]] svp::audio::AsrWord word_at(std::int64_t start, std::int64_t end);
// One final speaker segment over [start, end) samples.
[[nodiscard]] svp::audio::SpeakerSegment segment_at(std::string_view speaker_id,
                                                    std::int64_t start, std::int64_t end);

// Ordinary diarization without words: speaker one talks long enough for a
// vector, speaker two too briefly. One observation of each, the second fed
// nothing.
void stage_diarized_voice(VoiceStaging& staging);

// A completed transcript of one speaker over `words`, whose segment spans the
// whole audio: user_declared_single_speaker or fallback_one_speaker.
void stage_one_speaker_voice(VoiceStaging& staging, const std::string& diarization_status,
                             const std::vector<svp::audio::AsrWord>& words);

// Three microphones. Speakers one and two talk for kLongSpeech at the same
// time on their own streams; speaker three says too little.
void stage_microphone_voice(VoiceStaging& staging);
[[nodiscard]] std::string microphone_stream_id(int microphone);
[[nodiscard]] std::string microphone_audio_ref(int microphone);

}  // namespace svp::builder::test
