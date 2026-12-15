#pragma once

// A staged transcript as the audio stage leaves it for voice embedding: the
// analysis audio, the transcript writer's real records, and the diarization
// observations. The voice producer then runs on it for real, over the
// controlled sherpa-onnx (controlled_sherpa.hpp).

#include "svp/audio/asr_execution_boundary.hpp"
#include "svp/audio/diarization_window_map.hpp"
#include "svp/audio/sherpa_diarization.hpp"
#include "svp/audio/speaker_voice_embedding.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder::test {

inline constexpr std::string_view kAnalysisRef = "media/audio/analysis_mono_16k.wav";

// The media time of a sample boundary at the voice contract rate.
[[nodiscard]] std::int64_t sample_time_us(std::int64_t sample);

// `samples` samples at one PCM level. The controlled models tell speakers
// apart by level; level 0 is silence.
struct LevelRun {
  std::int64_t samples = 0;
  std::int16_t level = 0;
};

// The normalized samples the WAV reader gives for `runs`.
[[nodiscard]] std::vector<float> level_samples(const std::vector<LevelRun>& runs);

class VoiceStaging {
 public:
  // An empty staging directory beside a model cache with the voice bundle.
  explicit VoiceStaging(const std::string& name);
  ~VoiceStaging();
  VoiceStaging(const VoiceStaging&) = delete;
  VoiceStaging& operator=(const VoiceStaging&) = delete;

  [[nodiscard]] std::filesystem::path dir() const { return root_ / "staging"; }
  [[nodiscard]] std::filesystem::path model_cache() const { return root_ / "models"; }
  // A directory for a test's own files.
  [[nodiscard]] std::filesystem::path scratch() const { return root_ / "scratch"; }

  // Writes a 16 kHz mono WAV with the metadata chunk ffmpeg puts before the
  // samples.
  void write_audio(std::string_view ref, const std::vector<LevelRun>& runs) const;

  // Writes the transcript records of `boundary` with the transcript writer.
  void write_transcript(const svp::audio::AsrExecutionBoundary& boundary) const;

  // Diarizes the analysis audio and writes the transcript of `words`, as the
  // audio stage does, keeping the observations for embed().
  void diarize(const std::vector<svp::audio::AsrWord>& words,
               const svp::audio::DiarizationWindowDispatch& dispatch = {});

  // Runs the voice producer.
  [[nodiscard]] svp::audio::SpeakerVoiceEmbeddingRun embed() const;

  // What the producer is given besides the staged files.
  std::vector<svp::audio::DiarizationVoiceObservation> observations;
  std::map<std::int32_t, std::string> track_speaker_ids;
  std::map<std::string, std::string> microphone_stream_audio_refs;

 private:
  std::filesystem::path root_;
};

}  // namespace svp::builder::test
