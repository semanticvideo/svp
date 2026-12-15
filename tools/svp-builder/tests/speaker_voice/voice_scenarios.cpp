#include "speaker_voice/voice_scenarios.hpp"

#include <nlohmann/json.hpp>

#include <fstream>

namespace svp::builder::test {
namespace {

constexpr int kMicrophones = 3;

svp::audio::AsrExecutionBoundary completed_transcript(const std::string& diarization_status) {
  svp::audio::AsrExecutionBoundary boundary;
  boundary.asr_status = svp::audio::AsrStatus::ran;
  boundary.diarization_status = diarization_status;
  return boundary;
}

void add_words(svp::audio::AsrExecutionBoundary& boundary,
               const std::vector<svp::audio::AsrWord>& words) {
  boundary.reconciled_words.insert(boundary.reconciled_words.end(), words.begin(), words.end());
  boundary.reconciled_word_count = boundary.reconciled_words.size();
}

}  // namespace

svp::audio::AsrWord word_at(std::int64_t start, std::int64_t end) {
  return {.text = "word",
          .start_us = sample_time_us(start),
          .end_us = sample_time_us(end),
          .confidence = 0.5,
          .chunk_ordinal = 0};
}

svp::audio::SpeakerSegment segment_at(std::string_view speaker_id, std::int64_t start,
                                      std::int64_t end) {
  return {.id = "speakerseg_" + std::to_string(start),
          .speaker_id = std::string(speaker_id),
          .timing = {sample_time_us(start), sample_time_us(end)},
          .confidence = 1.0};
}

void stage_diarized_voice(VoiceStaging& staging) {
  staging.write_audio(kAnalysisRef,
                      {{kLongSpeech, kLevelOne},
                       {kShortSpeech, kLevelTwo},
                       {kAnalyzedSamples - kLongSpeech - kShortSpeech, 0}});
  auto boundary = completed_transcript("ran");
  boundary.one_speaker_mode = false;
  boundary.speaker_count = 2;
  boundary.speaker_segments = {segment_at(kSpeakerOne, 0, kLongSpeech),
                               segment_at(kSpeakerTwo, kLongSpeech, kLongSpeech + kShortSpeech)};
  staging.write_transcript(boundary);

  svp::audio::DiarizationVoiceObservation embedded;
  embedded.sampled_ranges = {{.start = 0, .end = kObservationSamples}};
  embedded.status = svp::audio::DiarizationEmbeddingStatus::embedded;
  // A unit vector no speaker's audio gives.
  embedded.embedding.assign(svp::audio::kVoiceEmbeddingDimension, 0.0F);
  embedded.embedding.at(kLevelThree) = 1.0F;
  embedded.final_tracks = {0};
  svp::audio::DiarizationVoiceObservation below_minimum;
  below_minimum.observation_ordinal = 1;
  below_minimum.status = svp::audio::DiarizationEmbeddingStatus::below_minimum;
  below_minimum.final_tracks = {1};
  staging.observations = {embedded, below_minimum};
  staging.track_speaker_ids = {{0, std::string(kSpeakerOne)}, {1, std::string(kSpeakerTwo)}};
}

void stage_one_speaker_voice(VoiceStaging& staging, const std::string& diarization_status,
                             const std::vector<svp::audio::AsrWord>& words) {
  staging.write_audio(kAnalysisRef, {{kAnalyzedSamples, kLevelOne}});
  auto boundary = completed_transcript(diarization_status);
  boundary.one_speaker_mode = true;
  boundary.speaker_count = 1;
  boundary.speaker_segments = {segment_at(kSpeakerOne, 0, kAnalyzedSamples)};
  add_words(boundary, words);
  staging.write_transcript(boundary);
}

std::string microphone_stream_id(int microphone) {
  return "astream_000" + std::to_string(microphone);
}

std::string microphone_audio_ref(int microphone) {
  return "media/audio/analysis_stream_00" + std::to_string(microphone) + "_mono_16k.wav";
}

void stage_microphone_voice(VoiceStaging& staging) {
  constexpr std::int16_t kLevels[kMicrophones] = {kLevelOne, kLevelTwo, kLevelThree};
  constexpr std::string_view kSpeakers[kMicrophones] = {kSpeakerOne, kSpeakerTwo, kSpeakerThree};
  auto boundary = completed_transcript("microphone_stream_assignment");
  boundary.one_speaker_mode = false;
  boundary.speaker_count = kMicrophones;
  nlohmann::json streams = nlohmann::json::array();
  nlohmann::json analysis = nlohmann::json::array();
  for (int microphone = 0; microphone < kMicrophones; ++microphone) {
    const std::string stream = microphone_stream_id(microphone);
    const std::string ref = microphone_audio_ref(microphone);
    staging.write_audio(ref, {{kAnalyzedSamples, kLevels[microphone]}});
    staging.microphone_stream_audio_refs[stream] = ref;
    streams.push_back(stream);
    analysis.push_back(ref);
    const bool brief = kSpeakers[microphone] == kSpeakerThree;
    add_words(boundary, {word_at(0, brief ? kShortSpeech : kLongSpeech)});
    boundary.word_speaker_assignments.emplace_back(kSpeakers[microphone]);
    boundary.speaker_source_audio_stream_ids.push_back(stream);
  }
  staging.write_audio(kAnalysisRef, {{kAnalyzedSamples, kLevelOne}});
  staging.write_transcript(boundary);
  std::ofstream(staging.dir() / "media" / "audio" / "audio_absence.json")
      << nlohmann::json{{"original_audio_stream_ids", streams},
                        {"microphone_analysis_refs", analysis}}
             .dump();
}

}  // namespace svp::builder::test
