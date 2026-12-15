#include "private.hpp"
#include "observation_fold.hpp"
#include "speaker_grouping.hpp"
#include "window_map.hpp"

#include "svp/core/memory_diagnostics.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>

namespace svp::audio {

using namespace sherpa_diarization_internal;
namespace {

std::size_t chunk_count_for_sample_count(std::size_t sample_count) {
  std::size_t total_chunks = 0;
  for (const auto& window : build_diarization_windows(sample_count)) {
    const std::size_t window_samples =
        window.process_end - window.process_start;
    total_chunks +=
        (window_samples +
         static_cast<std::size_t>(kMaxDiarizationChunkSamples) - 1) /
        static_cast<std::size_t>(kMaxDiarizationChunkSamples);
  }
  return total_chunks;
}

// The observations, each with the final speaker it was grouped into.
std::vector<DiarizationVoiceObservation> voice_observations_of(
    const std::vector<SpeakerObservation>& observations,
    const std::vector<int32_t>& final_speakers) {
  std::vector<DiarizationVoiceObservation> voice;
  voice.reserve(observations.size());
  for (std::size_t index = 0; index < observations.size(); ++index) {
    const SpeakerObservation& observation = observations[index];
    voice.push_back({.window_index = observation.window_index,
                     .observation_ordinal = observation.observation_ordinal,
                     .sampled_ranges = observation.voice.sample_ranges,
                     .status = observation.voice.status,
                     .embedding = observation.voice.embedding,
                     .final_tracks = {final_speakers[index]}});
  }
  return voice;
}

}  // namespace

std::size_t diarization_chunk_count(
    const std::filesystem::path& wav_path) {
  const PcmS16MonoWavInfo wav_info = read_pcm_s16le_mono_wav_info(wav_path);
  return chunk_count_for_sample_count(wav_info.sample_count);
}

SherpaDiarizationResult run_sherpa_diarization(
    const std::filesystem::path& wav_path,
    const std::filesystem::path& model_dir,
    const svp::models::SherpaThreadCounts& threads,
    const std::vector<AsrWord>& words,
    DiarizationProgressCallback on_progress,
    const DiarizationWindowDispatch& dispatch) {
  SherpaDiarizationResult result;
  if (threads.segmentation <= 0 || threads.embedding <= 0) {
    result.blockers.push_back(
        "sherpa-onnx needs positive segmentation and embedding thread counts");
    return result;
  }

  const SherpaDiarizationApi& api = get_api();
  if (!api.lib_handle || !api.create) {
    std::string blocker = "sherpa-onnx C API library not loaded. Attempted paths:";
    std::vector<std::string> attempted = sherpa_lib_paths_attempted();
    if (attempted.empty()) {
      blocker += " (none — library discovery was not triggered)";
    } else {
      for (std::size_t i = 0; i < attempted.size(); ++i) {
        blocker += "\n  [" + std::to_string(i + 1) + "] " + attempted[i];
      }
    }
    result.blockers.push_back(blocker);
    return result;
  }

  const DiarizationModelFiles model_files = diarization_model_files(model_dir);
  const std::filesystem::path segmentation_model = model_files.segmentation;
  const std::filesystem::path embedding_model = model_files.embedding;

  if (!std::filesystem::exists(segmentation_model)) {
    result.blockers.push_back("segmentation model not found: " + segmentation_model.string());
    return result;
  }
  if (!std::filesystem::exists(embedding_model)) {
    result.blockers.push_back("embedding model not found: " + embedding_model.string());
    return result;
  }

  PcmS16MonoWavInfo wav_info;
  try {
    wav_info = read_pcm_s16le_mono_wav_info(wav_path);
  } catch (const std::exception& e) {
    result.blockers.push_back(std::string("failed to read WAV: ") + e.what());
    return result;
  }

  if (wav_info.sample_count == 0) {
    result.blockers.push_back("WAV has no audio samples");
    return result;
  }

  const SherpaOnnxOfflineSpeakerDiarizationConfig config =
      diarization_pipeline_config(model_files, threads);

  // Speakers are told apart by voice alone, so diarization cannot run without
  // the extractor.
  if (!embedding_api_available(api)) {
    result.blockers.push_back(
        "sherpa-onnx embedding extractor C API not available; speakers cannot be told apart");
    return result;
  }
  const SherpaOnnxSpeakerEmbeddingExtractorConfig emb_config =
      diarization_extractor_config(model_files, threads);
  const void* extractor = api.emb_create(&emb_config);
  if (!extractor) {
    result.blockers.push_back(
        "sherpa-onnx failed to create speaker embedding extractor; speakers cannot be told apart");
    return result;
  }
  const int32_t embedding_dim = api.emb_dim(extractor);
  auto destroy_extractor = [&]() {
    if (extractor) {
      api.emb_destroy(extractor);
      extractor = nullptr;
    }
  };
  if (embedding_dim <= 0) {
    result.blockers.push_back(
        "sherpa-onnx speaker embedding extractor has no output dimension; speakers cannot be told "
        "apart");
    destroy_extractor();
    return result;
  }

  FoldedObservations folded;

  const auto windows = build_diarization_windows(wav_info.sample_count);
  const std::size_t total_chunks =
      chunk_count_for_sample_count(wav_info.sample_count);
  std::size_t completed_chunks = 0;
  if (on_progress && total_chunks > 0) {
    on_progress(0, total_chunks);
  }
  const auto complete_progress = [&]() {
    if (on_progress && completed_chunks < total_chunks) {
      on_progress(total_chunks, total_chunks);
    }
  };

  // Windows mapped elsewhere (diarization_window_map.hpp); a window without
  // a dispatched map is mapped here, exactly as when nothing is dispatched.
  std::optional<std::vector<std::optional<DiarizationWindowMap>>> dispatched;
  if (dispatch) {
    try {
      dispatched = dispatch(
          DiarizationWindowWork{
              .wav_path = wav_path,
              .sample_count = wav_info.sample_count,
              .window_count = windows.size(),
              .settings = {.threads = threads, .compute_embeddings = true}},
          on_progress);
    } catch (...) {
      destroy_extractor();
      throw;
    }
    if (dispatched && dispatched->size() != windows.size()) {
      destroy_extractor();
      throw AudioDispatchError("diarization dispatch returned " +
                               std::to_string(dispatched->size()) + " window maps for " +
                               std::to_string(windows.size()) + " windows");
    }
  }
  const std::function<void()> local_piece_progress = [&]() {
    ++completed_chunks;
    if (on_progress && !dispatched) {
      on_progress(completed_chunks, total_chunks);
    }
  };

  for (std::size_t wi = 0; wi < windows.size(); ++wi) {
    const auto& win = windows[wi];

    svp::core::trace_memory_event("diarization.window.start", {
        {"window_index", std::to_string(wi)},
        {"window_count", std::to_string(windows.size())},
        {"accepted_start", std::to_string(win.accepted_start)},
        {"accepted_end", std::to_string(win.accepted_end)},
        {"process_start", std::to_string(win.process_start)},
        {"process_end", std::to_string(win.process_end)},
        {"speaker_observation_count", std::to_string(folded.observations.size())}
    });

    DiarizationWindowOutcome window_outcome;
    if (dispatched && (*dispatched)[wi]) {
      window_outcome.map = std::move(*(*dispatched)[wi]);
      completed_chunks += window_outcome.map->pieces.size();
    } else {
      window_outcome = map_diarization_window(api, config, extractor, embedding_dim, wav_info,
                                              win, wi, local_piece_progress);
    }
    if (window_outcome.failure) {
      result.blockers.push_back(window_outcome.failure->blocker);
      destroy_extractor();
      return result;
    }
    const DiarizationWindowMap& window_map = *window_outcome.map;
    if (window_map.pieces.empty()) {
      continue;
    }

    const std::size_t earlier_observations = folded.observations.size();
    fold_window(window_map, embedding_dim, folded);
    svp::core::trace_memory_event("diarization.window.end", {
        {"window_index", std::to_string(wi)},
        {"window_observations",
         std::to_string(folded.observations.size() - earlier_observations)},
        {"speaker_observation_count", std::to_string(folded.observations.size())},
        {"preliminary_segments", std::to_string(folded.segments.size())}
    });
  }

  const std::vector<SpeakerObservation>& speaker_observations = folded.observations;
  std::vector<SherpaDiarizationSegment>& preliminary_segments = folded.segments;
  std::sort(preliminary_segments.begin(), preliminary_segments.end(),
            [](const SherpaDiarizationSegment& a,
               const SherpaDiarizationSegment& b) {
              if (a.start_sec != b.start_sec) return a.start_sec < b.start_sec;
              if (a.end_sec != b.end_sec) return a.end_sec < b.end_sec;
              return a.speaker_id < b.speaker_id;
            });

  result.preliminary_cluster_count = static_cast<int32_t>(speaker_observations.size());
  result.preliminary_segments = preliminary_segments;

  if (preliminary_segments.empty()) {
    result.ran = true;
    result.segments.clear();
    result.final_speaker_count = 0;
    result.reconciliation_method =
        "windowed_sherpa_5min_overlap_2s; no_speech_detected";
    destroy_extractor();
    complete_progress();
    return result;
  }

  const std::vector<int32_t> final_speakers =
      group_speaker_observations(speaker_observations, folded.overlapping);
  result.segments.reserve(preliminary_segments.size());
  for (SherpaDiarizationSegment seg : preliminary_segments) {
    seg.speaker_id = final_speakers[static_cast<std::size_t>(seg.speaker_id)];
    result.segments.push_back(seg);
  }
  result.final_speaker_count =
      *std::max_element(final_speakers.begin(), final_speakers.end()) + 1;

  result.final_speaker_fingerprints.assign(
      static_cast<std::size_t>(std::max(0, result.final_speaker_count)),
      std::vector<float>{});
  std::vector<int32_t> fingerprint_counts(
      static_cast<std::size_t>(std::max(0, result.final_speaker_count)), 0);
  for (std::size_t i = 0;
       i < preliminary_segments.size() && i < result.segments.size();
       ++i) {
    const int32_t observation_id = preliminary_segments[i].speaker_id;
    const int32_t final_speaker = result.segments[i].speaker_id;
    if (observation_id < 0 ||
        observation_id >= static_cast<int32_t>(speaker_observations.size()) ||
        final_speaker < 0 ||
        final_speaker >= result.final_speaker_count) {
      continue;
    }
    const std::vector<float>& embedding =
        speaker_observations[static_cast<std::size_t>(observation_id)].voice.embedding;
    if (!has_embedding_signal(embedding)) continue;

    std::vector<float>& prototype =
        result.final_speaker_fingerprints[static_cast<std::size_t>(final_speaker)];
    if (prototype.empty()) {
      prototype.assign(embedding.size(), 0.0f);
    }
    if (prototype.size() != embedding.size()) continue;
    for (std::size_t dim = 0; dim < embedding.size(); ++dim) {
      prototype[dim] += embedding[dim];
    }
    ++fingerprint_counts[static_cast<std::size_t>(final_speaker)];
  }
  for (std::size_t speaker = 0;
       speaker < result.final_speaker_fingerprints.size();
       ++speaker) {
    std::vector<float>& prototype = result.final_speaker_fingerprints[speaker];
    const int32_t count = fingerprint_counts[speaker];
    if (count <= 0 || prototype.empty()) continue;
    for (float& value : prototype) {
      value /= static_cast<float>(count);
    }
    normalize_embedding(prototype);
  }
  result.segment_fingerprint_similarities.assign(
      result.segments.size(),
      std::vector<float>(
          static_cast<std::size_t>(std::max(0, result.final_speaker_count)), -2.0f));
  for (std::size_t i = 0;
       i < preliminary_segments.size() && i < result.segments.size();
       ++i) {
    const int32_t observation_id = preliminary_segments[i].speaker_id;
    if (observation_id < 0 ||
        observation_id >= static_cast<int32_t>(speaker_observations.size())) {
      continue;
    }
    const std::vector<float>& embedding =
        speaker_observations[static_cast<std::size_t>(observation_id)].voice.embedding;
    if (!has_embedding_signal(embedding)) continue;
    for (int32_t speaker = 0; speaker < result.final_speaker_count; ++speaker) {
      const std::vector<float>& prototype =
          result.final_speaker_fingerprints[static_cast<std::size_t>(speaker)];
      if (!has_embedding_signal(prototype)) continue;
      result.segment_fingerprint_similarities[i][static_cast<std::size_t>(speaker)] =
          cosine_similarity(embedding, prototype);
    }
  }

  result.voice_observations =
      voice_observations_of(speaker_observations, final_speakers);

  if (!words.empty()) {
    try {
      result.word_speaker_assignments =
          assign_word_speakers_with_extractor(
              api, extractor, embedding_dim, wav_info, words, result);
    } catch (const WordVoiceError& error) {
      destroy_extractor();
      SherpaDiarizationResult not_run;
      not_run.blockers.push_back(error.what());
      return not_run;
    }
  }
  destroy_extractor();

  result.reconciliation_method = "windowed_sherpa_5min_5s_feed_overlap_2s; ";
  result.reconciliation_method += kSpeakerGroupingPolicy;

  result.ran = true;
  complete_progress();
  return result;
}


}  // namespace svp::audio
