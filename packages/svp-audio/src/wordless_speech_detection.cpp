#include "svp/audio/wordless_speech_detection.hpp"

#include "svp/audio/asr_chunk_context.hpp"
#include "svp/audio/wav_slice.hpp"
#include "svp/audio/whisper_cpp_model.hpp"
#include "svp/audio/whisper_pcm_reader.hpp"
#include "whisper_vad_speech.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <iomanip>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace svp::audio {
namespace {

std::string speech_region_id(std::size_t ordinal) {
  std::ostringstream id;
  id << "speech_" << std::setw(6) << std::setfill('0') << ordinal;
  return id.str();
}

std::set<std::string> analysis_wav_refs(const AsrExecutionBoundary& boundary) {
  return {boundary.input_refs.begin(), boundary.input_refs.end()};
}

// Speech in every chunk of one analysis WAV, on media time.
std::vector<DetectedSpeech> detect_speech(const std::filesystem::path& wav,
                                          const std::vector<AsrChunkPlan>& chunks,
                                          const std::string& wav_ref,
                                          const std::filesystem::path& vad_model,
                                          int vad_threads) {
#if defined(SVP_AUDIO_WHISPER_CPP_AVAILABLE)
  constexpr std::int64_t kMicrosecondsPerCentisecond = 10000;
  const std::vector<float> samples = read_whisper_pcm16_mono_wav(wav);
  std::vector<DetectedSpeech> detected;
  bool listened = false;
  for (const AsrChunkPlan& chunk : chunks) {
    if (chunk.input_ref != wav_ref) continue;
    listened = true;
    const AsrChunkContextPlan context = plan_asr_chunk_context(chunk);
    for (const VadSpeechSegment& segment : detect_vad_segments(
             vad_model,
             slice_wav_samples(samples, context.slice_start_us, context.slice_end_us),
             whisper_vad_default_params(), vad_threads)) {
      detected.push_back(
          {.timing = {.start_us = context.slice_start_us +
                                  segment.start_centiseconds * kMicrosecondsPerCentisecond,
                      .end_us = context.slice_start_us +
                                segment.end_centiseconds * kMicrosecondsPerCentisecond},
           .confidence = segment.speech_probability});
    }
  }
  if (!listened) {
    throw std::runtime_error("no transcript chunk covers the analysis audio " + wav_ref);
  }
  return detected;
#else
  (void)wav;
  (void)chunks;
  (void)wav_ref;
  (void)vad_model;
  (void)vad_threads;
  throw std::runtime_error("whisper.cpp is not available in this build");
#endif
}

std::vector<SpeechRegion> detect_regions(const AsrExecutionBoundary& boundary,
                                         const std::filesystem::path& staging_root,
                                         const std::filesystem::path& model_cache_root,
                                         int vad_threads) {
  const std::optional<std::filesystem::path> vad_model =
      find_whisper_ggml_vad_model(model_cache_root / boundary.vad_model_id);
  if (!vad_model.has_value()) {
    throw std::runtime_error("the Silero VAD model is not in the model cache");
  }
  const std::set<std::string> wav_refs = analysis_wav_refs(boundary);
  if (wav_refs.empty()) {
    throw std::runtime_error("the transcript names no analysis audio");
  }
  std::vector<DetectedSpeech> detected;
  for (const std::string& ref : wav_refs) {
    const std::vector<DetectedSpeech> heard =
        detect_speech(staging_root / ref, boundary.chunk_plan.chunks, ref, *vad_model,
                      vad_threads);
    detected.insert(detected.end(), heard.begin(), heard.end());
  }
  return speech_regions_from(std::move(detected), boundary.chunk_plan.total_duration_us);
}

}  // namespace

std::vector<SpeechRegion> speech_regions_from(std::vector<DetectedSpeech> detected,
                                              std::int64_t duration_us) {
  for (DetectedSpeech& speech : detected) {
    speech.timing.end_us = std::min(speech.timing.end_us, duration_us);
  }
  std::erase_if(detected, [](const DetectedSpeech& speech) {
    return speech.timing.end_us <= speech.timing.start_us;
  });
  std::sort(detected.begin(), detected.end(),
            [](const DetectedSpeech& left, const DetectedSpeech& right) {
              return std::pair(left.timing.start_us, left.timing.end_us) <
                     std::pair(right.timing.start_us, right.timing.end_us);
            });

  std::vector<SpeechRegion> regions;
  double weighted_confidence = 0.0;
  double joined_duration_us = 0.0;
  for (const DetectedSpeech& speech : detected) {
    if (regions.empty() || speech.timing.start_us > regions.back().timing.end_us) {
      regions.push_back({.id = speech_region_id(regions.size()),
                         .timing = speech.timing,
                         .confidence = 0.0,
                         .processor_id = std::string(kSpeechRegionProcessorId)});
      weighted_confidence = 0.0;
      joined_duration_us = 0.0;
    }
    SpeechRegion& region = regions.back();
    region.timing.end_us = std::max(region.timing.end_us, speech.timing.end_us);
    const auto duration = static_cast<double>(speech.timing.end_us - speech.timing.start_us);
    weighted_confidence += speech.confidence * duration;
    joined_duration_us += duration;
    region.confidence = weighted_confidence / joined_duration_us;
  }
  return regions;
}

void detect_speech_of_wordless_transcript(AsrExecutionBoundary& boundary,
                                          const std::filesystem::path& staging_root,
                                          const std::filesystem::path& model_cache_root,
                                          int vad_threads) {
  if (boundary.asr_status != AsrStatus::ran || boundary.reconciled_word_count > 0) {
    return;
  }
  try {
    boundary.speech_regions =
        detect_regions(boundary, staging_root, model_cache_root, vad_threads);
  } catch (const std::exception& error) {
    boundary.speech_regions.reset();
    boundary.asr_status = AsrStatus::blocked;
    boundary.blockers.push_back(
        std::string("the transcript has no words and speech detection failed: ") + error.what());
  }
}

nlohmann::json speech_region_processor_record(const AsrExecutionBoundary& boundary) {
  const std::set<std::string> wav_refs = analysis_wav_refs(boundary);
  return {
      {"id", kSpeechRegionProcessorId},
      {"name", "SVP speech detection for a transcript without words"},
      {"runtime", boundary.runtime},
      {"execution_provider", "cpu"},
      {"model_refs", {boundary.vad_model_id}},
      {"method", "silero_vad_with_whisper_cpp_default_parameters"},
      {"input_refs", nlohmann::json(wav_refs)},
      {"output_refs", {"transcript/speech_regions.jsonl"}},
      {"completed", true},
      {"speech_region_count",
       boundary.speech_regions.has_value() ? boundary.speech_regions->size() : 0},
  };
}

}  // namespace svp::audio
