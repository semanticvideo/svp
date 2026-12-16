#include "speaker_voice/voice_staging.hpp"

#include "speaker_voice/voice_model_bundle.hpp"

#include "svp/audio/diarization_boundary.hpp"
#include "svp/audio/transcript_writer.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"
#include "svp/audio/wordless_speech_detection.hpp"
#include "svp/models/reference_processor_model_ids.hpp"

#include <algorithm>
#include <fstream>
#include <random>
#include <stdexcept>

namespace svp::builder::test {
namespace {

namespace fs = std::filesystem;
namespace selection = svp::audio::voice_selection;

constexpr std::int64_t kMicrosecondsPerSecond = 1'000'000;
// Full scale of 16-bit PCM, as the WAV reader normalizes it.
constexpr float kPcmFullScale = 32768.0F;
constexpr svp::models::SherpaThreadCounts kThreads{.segmentation = 1, .embedding = 1};

void put(std::string& bytes, std::uint32_t value, int count) {
  for (int index = 0; index < count; ++index) {
    bytes += static_cast<char>(value >> (8 * index) & 0xFFU);
  }
}

std::int64_t sample_count(const std::vector<LevelRun>& runs) {
  std::int64_t count = 0;
  for (const LevelRun& run : runs) count += run.samples;
  return count;
}

}  // namespace

std::int64_t sample_time_us(std::int64_t sample) {
  return sample * kMicrosecondsPerSecond / selection::kVoiceContractSampleRateHz;
}

std::vector<float> level_samples(const std::vector<LevelRun>& runs) {
  std::vector<float> samples;
  for (const LevelRun& run : runs) {
    samples.insert(samples.end(), static_cast<std::size_t>(run.samples),
                   static_cast<float>(run.level) / kPcmFullScale);
  }
  return samples;
}

VoiceStaging::VoiceStaging(const std::string& name)
    : root_(fs::temp_directory_path() /
            ("svp-voice-" + name + "-" + std::to_string(std::random_device{}()))) {
  fs::create_directories(dir() / "transcript");
  fs::create_directories(scratch());
  (void)write_voice_bundle(model_cache() / svp::models::kSherpaOnnxDiarizationModelId);
}

VoiceStaging::~VoiceStaging() {
  std::error_code ignored;
  fs::remove_all(root_, ignored);
}

void VoiceStaging::write_audio(std::string_view ref, const std::vector<LevelRun>& runs) const {
  const std::string metadata = "INFO";
  const auto data_bytes = static_cast<std::uint32_t>(sample_count(runs) * sizeof(std::int16_t));
  constexpr std::uint32_t kRate = selection::kVoiceContractSampleRateHz;
  std::string header = "WAVEfmt ";
  put(header, 16, 4);
  put(header, 1, 2);
  put(header, 1, 2);
  put(header, kRate, 4);
  put(header, kRate * sizeof(std::int16_t), 4);
  put(header, sizeof(std::int16_t), 2);
  put(header, 16, 2);
  header += "LIST";
  put(header, static_cast<std::uint32_t>(metadata.size()), 4);
  header += metadata + "data";
  put(header, data_bytes, 4);

  const fs::path path = dir() / ref;
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  std::string riff = "RIFF";
  put(riff, static_cast<std::uint32_t>(header.size()) + data_bytes, 4);
  out << riff << header;
  for (const LevelRun& run : runs) {
    const std::vector<std::int16_t> samples(static_cast<std::size_t>(run.samples), run.level);
    out.write(reinterpret_cast<const char*>(samples.data()),
              static_cast<std::streamsize>(samples.size() * sizeof(std::int16_t)));
  }
  if (!out) throw std::runtime_error("cannot write " + path.string());
}

void VoiceStaging::write_transcript(const svp::audio::AsrExecutionBoundary& boundary) const {
  svp::audio::AsrExecutionBoundary heard = boundary;
  if (heard.asr_status == svp::audio::AsrStatus::ran && heard.reconciled_word_count == 0 &&
      !heard.speech_regions) {
    // A scenario without words is heard speaking where its speakers are.
    std::vector<svp::audio::DetectedSpeech> detected;
    std::int64_t end_us = 0;
    for (const svp::audio::SpeakerSegment& segment : heard.speaker_segments) {
      detected.push_back({.timing = segment.timing, .confidence = segment.confidence});
      end_us = std::max(end_us, segment.timing.end_us);
    }
    heard.speech_regions = svp::audio::speech_regions_from(std::move(detected), end_us);
  }
  (void)svp::audio::write_transcript_artifacts(heard, dir());
}

void VoiceStaging::diarize(const std::vector<svp::audio::AsrWord>& words,
                           const svp::audio::DiarizationWindowDispatch& dispatch) {
  const auto samples =
      static_cast<std::int64_t>(svp::audio::diarization_wav_sample_count(dir() / kAnalysisRef));
  auto diarization = svp::audio::execute_diarization_boundary(
      svp::audio::build_diarization_boundary(true, true, true, true, sample_time_us(samples)),
      dir(), model_cache(), kThreads, false, false, words, {}, dispatch);
  if (diarization.diarization_status != svp::audio::DiarizationStatus::ran) {
    std::string causes;
    for (const std::string& blocker : diarization.blockers) causes += " " + blocker;
    throw std::runtime_error("diarization did not run:" + causes);
  }
  track_speaker_ids.clear();
  const auto& tracks = diarization.raw_diar_result.segments;
  for (std::size_t index = 0; index < tracks.size(); ++index) {
    track_speaker_ids[tracks[index].speaker_id] = diarization.speaker_segments[index].speaker_id;
  }
  observations = diarization.raw_diar_result.voice_observations;

  svp::audio::AsrExecutionBoundary boundary;
  boundary.asr_status = svp::audio::AsrStatus::ran;
  boundary.reconciled_words = words;
  boundary.reconciled_word_count = words.size();
  boundary.one_speaker_mode = false;
  boundary.diarization_status =
      svp::audio::diarization_status_to_string(diarization.diarization_status);
  boundary.speaker_count = diarization.speaker_count;
  boundary.speaker_segments = diarization.speaker_segments;
  boundary.word_speaker_assignments = diarization.word_speaker_assignments;
  write_transcript(boundary);
}

svp::audio::SpeakerVoiceEmbeddingRun VoiceStaging::embed() const {
  return svp::audio::run_speaker_voice_embedding(
      {.staging_dir = dir(),
       .model_cache_root = model_cache(),
       .threads = kThreads,
       .observations = &observations,
       .track_speaker_ids = track_speaker_ids,
       .microphone_stream_audio_refs = microphone_stream_audio_refs});
}

}  // namespace svp::builder::test
