#pragma once

// Speech evidence for a completed transcript without words: whether anyone
// spoke at all (RC2 §11.2). The VAD inside each ASR chunk only picks what is
// decoded and keeps no record, so this runs the same Silero VAD, with the same
// parameters, over the same samples of every chunk, and keeps the regions it
// finds for transcript/speech_regions.jsonl. The VAD can hear quiet speech in
// one cut of the audio and not in another, so the chunks must be the ones the
// transcript was decoded from.

#include "svp/audio/asr_execution_boundary.hpp"
#include "svp/audio/transcript_records.hpp"

#include <cstdint>
#include <filesystem>
#include <nlohmann/json_fwd.hpp>
#include <string_view>
#include <vector>

namespace svp::audio {

// processor_id of the speech region records.
inline constexpr std::string_view kSpeechRegionProcessorId = "proc_whisper_cpp_vad_0001";

// Speech the VAD heard in one chunk of one analysis WAV, on media time.
struct DetectedSpeech {
  TimeSpan timing;
  // Mean VAD speech probability over the interval.
  double confidence = 0.0;
};

// Speech region records of everything heard in `duration_us` of media, in
// time order without overlap. Intervals that overlap or touch, as when several
// microphones hear one voice, join into one region whose confidence is their
// duration-weighted mean. Speech past the end of the media is left out.
[[nodiscard]] std::vector<SpeechRegion> speech_regions_from(std::vector<DetectedSpeech> detected,
                                                            std::int64_t duration_us);

// Sets boundary.speech_regions when the transcript completed without words,
// from every analysis WAV it was decoded from (one per microphone). Any other
// transcript is left as it is. A failure blocks the transcript, as an ASR
// failure does: it never reads as the absence of speech.
void detect_speech_of_wordless_transcript(AsrExecutionBoundary& boundary,
                                          const std::filesystem::path& staging_root,
                                          const std::filesystem::path& model_cache_root,
                                          int vad_threads);

// The provenance/processors.jsonl record of the detection above.
[[nodiscard]] nlohmann::json speech_region_processor_record(const AsrExecutionBoundary& boundary);

}  // namespace svp::audio
