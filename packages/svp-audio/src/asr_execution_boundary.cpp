#include "svp/audio/asr_execution_boundary.hpp"
#include "svp/audio/asr_chunk_context.hpp"
#include "svp/audio/asr_chunk_run.hpp"
#include "svp/audio/asr_slice_workspace.hpp"
#include "svp/audio/transcript_records.hpp"
#include "svp/audio/whisper_cpp_model.hpp"
#include "svp/audio/whisper_model.hpp"
#include "svp/core/memory_diagnostics.hpp"
#include "svp/models/manifest.hpp"
#include "svp/models/runtime.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>

namespace svp::audio {
namespace {

void write_json_file(const std::filesystem::path& path, const nlohmann::json& value) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream output(path);
  if (!output) {
    throw std::runtime_error("unable to open staged ASR JSON artifact: " + path.string());
  }
  output << value.dump(2) << "\n";
}

void write_jsonl_file(const std::filesystem::path& path,
                      const std::vector<nlohmann::json>& records) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream output(path);
  if (!output) {
    throw std::runtime_error("unable to open staged ASR JSONL artifact: " + path.string());
  }
  for (const nlohmann::json& record : records) {
    output << record.dump() << "\n";
  }
}

void write_empty_jsonl(const std::filesystem::path& path) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream output(path);
  if (!output) {
    throw std::runtime_error("unable to open staged ASR JSONL artifact: " + path.string());
  }
}

std::string word_id_for_ordinal(std::size_t ordinal) {
  std::ostringstream output;
  output << "word_" << std::setw(6) << std::setfill('0') << ordinal;
  return output.str();
}

nlohmann::json transcript_summary_json(std::int64_t duration_us,
                                       std::size_t word_count,
                                       std::size_t speaker_count,
                                       const std::string& source_audio_id,
                                       const std::string& processor_id,
                                       bool blocked) {
  nlohmann::json language;
  if (blocked || word_count == 0) {
    language = {
        {"primary", "und"},
        {"detected", nlohmann::json::array()},
        {"mode", "undetermined"},
        {"confidence", 0.0},
    };
  } else {
    language = {
        {"primary", "en"},
        {"detected", {"en"}},
        {"mode", "single"},
        {"confidence", 0.0},
    };
  }

  return {
      {"language", language},
      {"duration_us", duration_us},
      {"word_count", word_count},
      {"speaker_count", speaker_count},
      {"source_audio_id", source_audio_id},
      {"processor_id", processor_id},
  };
}

nlohmann::json speaker_record_json(const std::string& speaker_id,
                                   const std::string& processor_id,
                                   std::int64_t total_speech_us) {
  return {
      {"id", speaker_id},
      {"display_name", "Speaker 1"},
      {"total_speech_us", total_speech_us},
      {"confidence", 0.0},
      {"processor_id", processor_id},
  };
}

nlohmann::json asr_timing_fields(const AsrExecutionBoundary& boundary) {
  const bool aligned = boundary.alignment_status == "applied" ||
                       boundary.alignment_status == "partial";
  return {
      {"timestamp_method",
       boundary.alignment_status == "applied"
           ? "wav2vec2_espeak_ctc_forced_alignment_with_nle_boundary_rules"
           : (aligned
                  ? "wav2vec2_espeak_ctc_forced_alignment_with_nle_boundary_"
                    "rules_and_whisper_dtw_fallback"
                  : "whisper_cpp_dtw_token_onsets_with_vad_region_caps")},
      {"timestamp_precision",
       aligned ? "20ms_ctc_phone_frames_with_phonetic_boundary_rules"
               : "centisecond_dtw_onsets_with_vad_region_caps_and_t1_word_"
                 "ends"},
      {"timestamp_note",
       aligned
           ? "Word starts come from a wav2vec2 espeak phoneme CTC forced "
             "alignment over the Whisper transcript, converted to "
             "packed-word boundaries by phonetic transition rules; words "
             "the pronunciation lexicon cannot resolve keep whisper.cpp "
             "DTW timing."
           : "Word starts use whisper.cpp DTW token onsets, capped by t0 "
             "within a VAD speech region or by the VAD region onset across "
             "a speech gap; invalid DTW onsets fall back to t0/t1. Word "
             "ends use decoder token t1, clamped to the next word onset "
             "and converted from centiseconds to integer microseconds."},
      {"alignment_model_id", boundary.alignment_model_id},
      {"alignment_status", boundary.alignment_status},
  };
}

nlohmann::json chunk_provenance_record(
    const AsrChunkPlan& chunk,
    const AsrExecutionBoundary& boundary,
    const std::string& asr_status) {
  nlohmann::json asr_limitations = asr_timing_fields(boundary);
  asr_limitations.merge_patch({
      {"vad_method", "whisper_cpp_builtin_silero_vad"},
      {"vad_model_id", boundary.vad_model_id},
      {"vad_status", boundary.vad_model_verified
           ? "verified"
           : (boundary.vad_model_available ? "unverified" : "missing")},
      {"confidence_status", "whisper_cpp_token_probability_mean"},
      {"speaker_mode", "one_speaker_fallback"},
  });

  return {
      {"chunk_id", chunk.chunk_id},
      {"processor_id", boundary.processor_id},
      {"source_start_us", chunk.source_start_us},
      {"source_end_us", chunk.source_end_us},
      {"overlap_before_us", chunk.overlap_before_us},
      {"overlap_after_us", chunk.overlap_after_us},
      {"model_id", chunk.model_id},
      {"runtime", chunk.runtime},
      {"asr_status", asr_status},
      {"asr_limitations", asr_limitations},
  };
}

}  // namespace

bool check_asr_model_in_cache(const std::string& model_id,
                              const std::filesystem::path& model_cache_root) {
  if (model_cache_root.empty()) {
    return false;
  }

  const std::filesystem::path model_dir = model_cache_root / model_id;
  if (!std::filesystem::exists(model_dir)) {
    return false;
  }

  const std::filesystem::path manifest_path = model_dir / "model.svpmodel.json";
  if (!std::filesystem::exists(manifest_path)) {
    return false;
  }

  return true;
}

bool verify_asr_model_files(const std::string& model_id,
                            const std::filesystem::path& model_cache_root) {
  if (model_cache_root.empty()) {
    return false;
  }

  const std::filesystem::path model_dir = model_cache_root / model_id;
  const std::filesystem::path manifest_path = model_dir / "model.svpmodel.json";
  if (!std::filesystem::exists(manifest_path)) {
    return false;
  }

  try {
    const svp::models::ModelBundleManifest manifest =
        svp::models::load_model_bundle_manifest(manifest_path);

    for (const auto& file : manifest.files) {
      const std::filesystem::path file_path = model_dir / file.path;
      if (!std::filesystem::exists(file_path)) {
        return false;
      }
    }

    return true;
  } catch (...) {
    return false;
  }
}

std::string asr_status_to_string(AsrStatus status) {
  switch (status) {
    case AsrStatus::planned: return "planned";
    case AsrStatus::blocked: return "blocked";
    case AsrStatus::ran: return "ran";
  }
  return "unknown";
}

AsrExecutionBoundary build_asr_execution_boundary(const AsrChunkPlanResult& chunk_plan,
                                                   bool analysis_audio_available,
                                                   bool model_runtime_available,
                                                   bool model_available,
                                                   bool model_verified,
                                                   const std::string& analysis_audio_ref) {
  AsrExecutionBoundary boundary;
  boundary.chunk_plan = chunk_plan;
  boundary.analysis_audio_available = analysis_audio_available;
  boundary.model_runtime_available = model_runtime_available;
  boundary.model_available = model_available;
  boundary.model_verified = model_verified;

  boundary.input_refs = {analysis_audio_ref};

  for (const AsrChunkPlan& chunk : chunk_plan.chunks) {
    boundary.staged_chunk_output_refs.push_back(chunk.output_ref);
  }

  if (!analysis_audio_available) {
    boundary.blockers.push_back("analysis audio is not staged for ASR execution");
  }
  if (!model_runtime_available) {
    boundary.blockers.push_back(
        "whisper.cpp runtime is not available for ASR execution");
  }
  if (!model_available) {
    boundary.blockers.push_back("Whisper ASR model is not available in model cache");
  }
  if (model_available && !model_verified) {
    boundary.blockers.push_back("Whisper ASR model manifest/required files could not be verified");
  }
  if (chunk_plan.chunks.empty()) {
    boundary.blockers.push_back("no ASR chunks are available to process");
  }

  if (!boundary.blockers.empty()) {
    boundary.asr_status = AsrStatus::blocked;
  }

  return boundary;
}

AsrExecutionBoundary execute_asr_boundary(AsrExecutionBoundary boundary,
                                          const std::filesystem::path& staging_root,
                                          const std::filesystem::path& model_cache_root,
                                          const WhisperRuntimeThreads& threads,
                                          AsrChunkProgressCallback on_chunk_progress,
                                          const AsrChunkDispatch& dispatch) {
  std::filesystem::path vad_model_path;
  try {
    const std::filesystem::path vad_model_dir =
        model_cache_root / boundary.vad_model_id;
    const std::optional<std::filesystem::path> resolved_vad_model =
        find_whisper_ggml_vad_model(vad_model_dir);
    boundary.vad_model_available = resolved_vad_model.has_value();
    boundary.vad_model_verified =
        boundary.vad_model_available &&
        verify_asr_model_files(boundary.vad_model_id, model_cache_root);
    if (!boundary.vad_model_available) {
      boundary.blockers.push_back(
          "Whisper.cpp Silero VAD model is not available in model cache; "
          "ASR execution requires verified VAD");
    } else if (!boundary.vad_model_verified) {
      boundary.blockers.push_back(
          "Whisper.cpp Silero VAD model manifest/required files could not be verified");
    } else {
      vad_model_path = *resolved_vad_model;
    }
  } catch (const std::exception& error) {
    boundary.vad_model_available = false;
    boundary.vad_model_verified = false;
    boundary.blockers.push_back(std::string("Whisper.cpp Silero VAD model resolution failed: ") +
                                error.what());
  }

  // The phoneme aligner refines word timing only; a missing or unverified
  // bundle never blocks ASR because whisper.cpp DTW timing is the
  // deterministic fallback.
  std::filesystem::path aligner_model_dir;
  try {
    const std::filesystem::path aligner_dir =
        model_cache_root / boundary.alignment_model_id;
    boundary.alignment_model_available =
        std::filesystem::exists(aligner_dir / "model.svpmodel.json");
    boundary.alignment_model_verified =
        boundary.alignment_model_available &&
        verify_asr_model_files(boundary.alignment_model_id, model_cache_root);
    if (boundary.alignment_model_verified) {
      aligner_model_dir = aligner_dir;
      boundary.alignment_status = "resolved";
    } else {
      boundary.alignment_status =
          boundary.alignment_model_available ? "unverified" : "missing";
    }
  } catch (const std::exception&) {
    boundary.alignment_model_available = false;
    boundary.alignment_model_verified = false;
    boundary.alignment_status = "resolution_failed";
  }

  if (!boundary.blockers.empty()) {
    boundary.asr_status = AsrStatus::blocked;
    boundary.transcript_written = false;
    boundary.words_written = false;
    boundary.speakers_written = false;
    boundary.chunk_provenance_written = false;
    return boundary;
  }

  try {
    const std::filesystem::path model_dir = model_cache_root / boundary.model_id;
    if (boundary.input_refs.size() != 1 || boundary.input_refs.front().empty()) {
      throw std::runtime_error("ASR execution requires exactly one analysis audio input_ref");
    }
    const std::filesystem::path input_wav = staging_root / boundary.input_refs.front();
    if (!std::filesystem::exists(input_wav)) {
      throw std::runtime_error("staged analysis WAV file not found: " + input_wav.string());
    }

    // Chunks dispatched elsewhere (asr_chunk_run.hpp); a chunk without a
    // dispatched outcome runs here, exactly as when nothing is dispatched.
    std::optional<std::vector<std::optional<AsrChunkOutcome>>> dispatched;
    if (dispatch) {
      AsrChunkWork work{.input_wav = input_wav,
                        .chunks = boundary.chunk_plan.chunks,
                        .model_id = boundary.model_id,
                        .vad_model_id = boundary.vad_model_id,
                        .alignment_model_id = std::nullopt,
                        .threads = threads};
      if (!aligner_model_dir.empty()) {
        work.alignment_model_id = boundary.alignment_model_id;
      }
      dispatched = dispatch(work, on_chunk_progress);
      if (dispatched && dispatched->size() != boundary.chunk_plan.chunks.size()) {
        throw AudioDispatchError("ASR dispatch returned " + std::to_string(dispatched->size()) +
                                 " chunk outcomes for " +
                                 std::to_string(boundary.chunk_plan.chunks.size()) + " chunks");
      }
    }
    const AsrChunkModels chunk_models{.model_dir = model_dir,
                                      .vad_model_path = vad_model_path,
                                      .aligner_model_dir = aligner_model_dir};

    // Per-execution slice directory: concurrent builds must never share or
    // overwrite each other's chunk slices. Removed when this scope exits.
    const AsrSliceWorkspace slice_workspace;
    const std::filesystem::path& temp_slice_dir = slice_workspace.path();

    std::vector<std::vector<AsrWord>> chunk_words;
    chunk_words.reserve(boundary.chunk_plan.chunks.size());
    std::vector<std::string> chunk_alignment_status;
    svp::core::check_memory_limit("asr.boundary.begin", {
        {"chunk_count", std::to_string(boundary.chunk_plan.chunks.size())},
        {"input_wav", input_wav.string()},
        {"model_dir", model_dir.string()}
    });

    for (std::size_t i = 0; i < boundary.chunk_plan.chunks.size(); ++i) {
      const AsrChunkPlan& chunk = boundary.chunk_plan.chunks[i];
      if (i == 0 || ((i + 1) % 10) == 0 ||
          i + 1 == boundary.chunk_plan.chunks.size()) {
        svp::core::check_memory_limit("asr.chunk.begin", {
            {"index", std::to_string(i)},
            {"chunk_id", chunk.chunk_id},
            {"total", std::to_string(boundary.chunk_plan.chunks.size())},
            {"start_us", std::to_string(chunk.source_start_us)},
            {"end_us", std::to_string(chunk.source_end_us)}
        });
      }

      // A dispatcher reports its own progress as its tasks finish.
      if (on_chunk_progress && !dispatched) {
        on_chunk_progress(i, boundary.chunk_plan.chunks.size());
      }

      AsrChunkOutcome outcome;
      if (dispatched && (*dispatched)[i]) {
        outcome = std::move(*(*dispatched)[i]);
      } else {
        outcome = run_asr_chunk(input_wav, chunk, static_cast<std::int64_t>(i), chunk_models,
                                threads, temp_slice_dir);
      }
      if (i == 0 || ((i + 1) % 10) == 0 ||
          i + 1 == boundary.chunk_plan.chunks.size()) {
        svp::core::check_memory_limit("asr.chunk.after_inference", {
            {"index", std::to_string(i)},
            {"chunk_id", chunk.chunk_id},
            {"ran", outcome.ran ? "true" : "false"},
            {"word_count", std::to_string(outcome.decoded_word_count)}
        });
      }

      if (!outcome.ran) {
        for (const std::string& blocker : outcome.blockers) {
          if (std::find(boundary.blockers.begin(), boundary.blockers.end(), blocker) ==
              boundary.blockers.end()) {
            boundary.blockers.push_back(blocker);
          }
        }
        chunk_words.push_back({});
        continue;
      }

      boundary.words_dropped_at_chunk_end += outcome.words_dropped_at_chunk_end;
      chunk_words.push_back(std::move(outcome.words));
      chunk_alignment_status.push_back(outcome.alignment_status);
    }
    if (boundary.alignment_status == "resolved") {
      const auto count = [&](const std::string& status) {
        return static_cast<std::size_t>(std::count(
            chunk_alignment_status.begin(), chunk_alignment_status.end(),
            status));
      };
      if (!chunk_alignment_status.empty() &&
          count("applied") == chunk_alignment_status.size()) {
        boundary.alignment_status = "applied";
      } else if (count("applied") + count("applied_partial") > 0) {
        boundary.alignment_status = "partial";
      } else {
        boundary.alignment_status = "fallback";
      }
    }
    svp::core::check_memory_limit("asr.boundary.after_chunks", {
        {"chunk_count", std::to_string(boundary.chunk_plan.chunks.size())},
        {"chunk_word_vectors", std::to_string(chunk_words.size())}
    });

    if (on_chunk_progress) {
      on_chunk_progress(boundary.chunk_plan.chunks.size(),
                        boundary.chunk_plan.chunks.size());
    }

    if (!boundary.blockers.empty()) {
      boundary.asr_status = AsrStatus::blocked;
      boundary.transcript_written = false;
      boundary.words_written = false;
      boundary.speakers_written = false;
      boundary.chunk_provenance_written = false;
      return boundary;
    }

    boundary.reconciled_words =
        reconcile_overlapping_chunks(chunk_words, boundary.chunk_plan.chunks);
    boundary.raw_word_count = 0;
    for (const auto& cw : chunk_words) {
      boundary.raw_word_count += cw.size();
    }
    boundary.reconciled_word_count = boundary.reconciled_words.size();
    boundary.speaker_count = 1;
    boundary.asr_status = AsrStatus::ran;
    svp::core::check_memory_limit("asr.boundary.complete", {
        {"raw_word_count", std::to_string(boundary.raw_word_count)},
        {"reconciled_word_count", std::to_string(boundary.reconciled_word_count)}
    });
  } catch (const AudioDispatchError&) {
    throw;
  } catch (const std::exception& error) {
    boundary.asr_status = AsrStatus::blocked;
    boundary.blockers.push_back(std::string("ASR execution blocked: ") + error.what());
    boundary.transcript_written = false;
    boundary.words_written = false;
    boundary.speakers_written = false;
    boundary.chunk_provenance_written = false;
  }

  return boundary;
}

nlohmann::json asr_execution_boundary_to_json(const AsrExecutionBoundary& boundary) {
  nlohmann::json chunk_refs = nlohmann::json::array();
  for (const std::string& ref : boundary.staged_chunk_output_refs) {
    chunk_refs.push_back(ref);
  }

  nlohmann::json asr_limitations = asr_timing_fields(boundary);
  asr_limitations.merge_patch({
      {"vad_method", "whisper_cpp_builtin_silero_vad"},
      {"vad_model_id", boundary.vad_model_id},
      {"vad_status", boundary.vad_model_verified
           ? "verified"
           : (boundary.vad_model_available ? "unverified" : "missing")},
      {"vad_note", "The built-in whisper.cpp VAD uses whisper_vad_default_params() and restricts transcription to detected speech segments. Missing or unverified VAD is a blocker."},
      {"confidence_status", "whisper_cpp_token_probability_mean"},
      {"confidence_note", "Per-word confidence is the mean of selected-token decoder softmax probabilities for the word's constituent tokens. This is uncalibrated model confidence, not a calibrated probability."},
      {"speaker_mode", boundary.diarization_status == "fallback_one_speaker"
           ? "one_speaker_fallback"
           : (boundary.diarization_status == "user_declared_single_speaker"
                ? "user_declared_single_speaker"
                : (boundary.diarization_status == "microphone_stream_assignment"
                     ? "camera_microphone_stream_locked"
                     : "diarization_assigned"))},
  });

  nlohmann::json segments_json = nlohmann::json::array();
  for (const SpeakerSegment& seg : boundary.speaker_segments) {
    segments_json.push_back(speaker_segment_to_json(seg));
  }

  return {
      {"processor_id", boundary.processor_id},
      {"model_id", boundary.model_id},
      {"runtime", boundary.runtime},
      {"execution_provider", boundary.execution_provider},
      {"input_refs", boundary.input_refs},
      {"staged_chunk_output_refs", chunk_refs},
      {"transcript_output_ref", boundary.transcript_output_ref},
      {"words_output_ref", boundary.words_output_ref},
      {"speakers_output_ref", boundary.speakers_output_ref},
      {"chunk_provenance_ref", boundary.chunk_provenance_ref},
      {"analysis_audio_available", boundary.analysis_audio_available},
      {"model_runtime_available", boundary.model_runtime_available},
      {"model_available", boundary.model_available},
      {"model_verified", boundary.model_verified},
      {"vad_model_id", boundary.vad_model_id},
      {"vad_model_available", boundary.vad_model_available},
      {"vad_model_verified", boundary.vad_model_verified},
      {"alignment_model_id", boundary.alignment_model_id},
      {"alignment_model_available", boundary.alignment_model_available},
      {"alignment_model_verified", boundary.alignment_model_verified},
      {"alignment_status", boundary.alignment_status},
      {"asr_status", asr_status_to_string(boundary.asr_status)},
      {"transcript_written", boundary.transcript_written},
      {"words_written", boundary.words_written},
      {"speakers_written", boundary.speakers_written},
      {"chunk_provenance_written", boundary.chunk_provenance_written},
      {"raw_word_count", boundary.raw_word_count},
      {"words_dropped_at_chunk_end", boundary.words_dropped_at_chunk_end},
      {"reconciled_word_count", boundary.reconciled_word_count},
      {"speaker_count", boundary.speaker_count},
      {"one_speaker_mode", boundary.one_speaker_mode},
      {"diarization_status", boundary.diarization_status},
      {"diarization_processor_id", boundary.diarization_processor_id},
      {"diarization_note", boundary.diarization_note},
      {"diarization_blockers", boundary.diarization_blockers},
      {"speaker_segments", segments_json},
      {"speaker_source_audio_stream_ids",
       boundary.speaker_source_audio_stream_ids},
      {"speaker_source_audio_stream_groups",
       boundary.speaker_source_audio_stream_groups},
      {"asr_limitations", asr_limitations},
      {"blockers", boundary.blockers},
      {"chunk_plan", asr_chunk_plan_to_json(boundary.chunk_plan)},
  };
}

}  // namespace svp::audio
