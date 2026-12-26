#include "audio_stage.hpp"
#include "embedding_coverage_switches.hpp"
#include "engine/audio_work_dispatch.hpp"
#include "microphone_asr_stage.hpp"
#include "processor_provenance.hpp"

#include "svp/audio/asr_chunk_planner.hpp"
#include "svp/audio/asr_execution_boundary.hpp"
#include "svp/audio/audio_extraction_executor.hpp"
#include "svp/audio/audio_stage_plan.hpp"
#include "svp/audio/diarization_boundary.hpp"
#include "svp/audio/sherpa_diarization.hpp"
#include "svp/audio/speaker_voice_embedding.hpp"
#include "svp/audio/transcript_writer.hpp"
#include "svp/audio/vad_execution_boundary.hpp"
#include "svp/audio/whisper_model.hpp"
#include "svp/audio/whisper_cpp_backend.hpp"
#include "svp/audio/wordless_speech_detection.hpp"
#include "svp/media/canonical_timing.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/package/embedding_coverage_category.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace svp::builder {

namespace {

// The audio plan is a pure function of the source, its probe, and the tools,
// so the extract and transcribe stages each derive the same plan. Extraction
// stages its processor records in its own fragment; the package entities stage
// composes provenance/processors.jsonl (processor_provenance.hpp).
svp::audio::AudioStagePlan plan_audio_stage(const BuildPipelineOptions& options,
                                            const svp::media::MediaIngestPlan& plan,
                                            bool model_runtime_available) {
  svp::audio::AudioStagePlan audio_plan = svp::audio::build_audio_stage_plan(
      options.source_path, plan.probe, executable_exists(options.ffmpeg_path),
      options.ffmpeg_path, model_runtime_available, options.ffprobe_path);
  audio_plan.extraction_plan.processor_provenance.output_ref =
      stage_processor_fragment_ref(processor_fragment::kAudioExtract);
  return audio_plan;
}

svp::audio::AudioStagePlan plan_audio_stage(const BuildPipelineContext& context) {
  return plan_audio_stage(context.options, context.plan, context.model_runtime_available);
}

// Diarization is required (neither --allow-fallback-diarization nor
// --force-single-speaker) but cannot run: the diarization stage fails and the
// transcribe stage stops the build.
AudioStageExit stop_without_diarization(BuildPipelineContext& context, std::string reason) {
  emit_stage_failed(context, ProgressStageId::diarization, reason);
  return AudioStageExit{.exit_code = kBuildFailedExitCode, .reason = std::move(reason)};
}

// The first line of each blocker, for a one-line reason.
std::string blocker_summary(const std::vector<std::string>& blockers) {
  std::string summary;
  for (const std::string& blocker : blockers) {
    summary += (summary.empty() ? "" : "; ") + blocker.substr(0, blocker.find('\n'));
  }
  return summary;
}

// The evidence a voice embedding run reads besides the staged transcript.
struct VoiceEmbeddingInputs {
  // Ordinary diarization only.
  const std::vector<svp::audio::DiarizationVoiceObservation>* observations = nullptr;
  std::map<int32_t, std::string> track_speaker_ids;
  std::map<std::string, std::string> microphone_stream_audio_refs;
};

// The voice run's sets and vectors in the embedding join's form.
svp::vision::EmbeddingGenerationResult voice_embedding_result(
    svp::audio::SpeakerVoiceEmbeddingRun&& run) {
  svp::vision::EmbeddingGenerationResult produced;
  if (run.vectors.empty()) {
    return produced;
  }
  const std::string set_id(svp::audio::kVoiceEmbeddingSetId);
  produced.sets.push_back({.id = set_id,
                           .modality = std::string(svp::audio::kVoiceEmbeddingModality),
                           .model_id = run.model.model_id,
                           .model_bundle_id = run.model.model_bundle_id,
                           .model_blake3 = run.model.model_blake3,
                           .model_file_blake3 = run.model.model_file_blake3,
                           .preprocessing_id = std::string(svp::audio::kVoicePreprocessingId),
                           .source_slug = {},
                           .dimension = svp::audio::kVoiceEmbeddingDimension});
  for (svp::audio::SpeakerVoiceVector& vector : run.vectors) {
    produced.embeddings.push_back({.source_id = vector.input_ref,
                                   .set_id = set_id,
                                   .input_kind = std::move(vector.input_kind),
                                   .input_ref = vector.input_ref,
                                   .source_order = vector.source_order,
                                   .start_us = vector.start_us,
                                   .end_us = vector.end_us,
                                   .sample_time_us = -1,
                                   .source_frame_ref = {},
                                   .vector = std::move(vector.vector)});
  }
  produced.model_id = run.model.model_id;
  produced.model_bundle_id = run.model.model_bundle_id;
  produced.embedding_generation_run = true;
  return produced;
}

// Speaker voice embedding (RC2 §16.2.8) over the staged transcript, once the
// category is built. With --voice-embeddings=off every speaker records the
// requested omission and nothing else is written. Returns the lane's exit
// when voice embedding fails: a failure is never an omission.
std::optional<AudioStageExit> run_voice_embedding(
    BuildPipelineContext& context, const std::filesystem::path& model_cache_root,
    const VoiceEmbeddingInputs& inputs, svp::vision::EmbeddingGenerationResult* voice_embeddings) {
  using svp::package::EmbeddingCoverageCategory;
  if (!svp::package::embedding_coverage_category_info(EmbeddingCoverageCategory::speaker_voice)
           .active) {
    return std::nullopt;
  }
  try {
    if (!embedding_coverage_category_enabled(EmbeddingCoverageCategory::speaker_voice,
                                             context.options.capability_switches)) {
      svp::audio::write_speaker_voice_omission(context.staging_dir);
      return std::nullopt;
    }
    svp::audio::SpeakerVoiceEmbeddingRun run = svp::audio::run_speaker_voice_embedding(
        {.staging_dir = context.staging_dir,
         .model_cache_root = model_cache_root,
         .threads = context.thread_plan.sherpa,
         .observations = inputs.observations,
         .track_speaker_ids = inputs.track_speaker_ids,
         .microphone_stream_audio_refs = inputs.microphone_stream_audio_refs});
    if (!run.processor_record.is_null()) {
      write_stage_processor_fragment(context.staging_dir, processor_fragment::kVoiceEmbedding,
                                     {run.processor_record});
    }
    if (voice_embeddings != nullptr) {
      *voice_embeddings = voice_embedding_result(std::move(run));
    }
  } catch (const svp::audio::SpeakerVoiceEmbeddingError& error) {
    // Leaving the vectors out is no way around an extractor diarization needs.
    const bool diarization_needs_the_cause =
        inputs.observations != nullptr &&
        dynamic_cast<const svp::audio::VoiceExtractorError*>(&error) != nullptr;
    return AudioStageExit{
        .exit_code = kBuildFailedExitCode,
        .reason = std::string("speaker voice embedding failed: ") + error.what() +
                  (diarization_needs_the_cause
                       ? std::string()
                       : "; build with " +
                             std::string(svp::package::kVoiceEmbeddingsSwitch.flag) +
                             "=off to leave voice vectors out")};
  }
  return std::nullopt;
}

}  // namespace

bool audio_uses_microphone_path(const BuildPipelineOptions& options,
                                const svp::media::MediaIngestPlan& plan,
                                bool model_runtime_available) {
  return plan_audio_stage(options, plan, model_runtime_available)
             .extraction_plan.microphone_analysis_streams.size() > 1;
}

nlohmann::json audio_extract_stage_state_to_json(const AudioExtractStageState& state) {
  return {{"audio_json", state.audio_json},
          {"analysis_audio_written", state.analysis_audio_written},
          {"microphone_streams_staged", state.microphone_streams_staged}};
}

AudioExtractStageState audio_extract_stage_state_from_json(const nlohmann::json& value) {
  AudioExtractStageState state;
  state.audio_json = value.at("audio_json");
  state.analysis_audio_written = value.at("analysis_audio_written").get<bool>();
  state.microphone_streams_staged =
      value.at("microphone_streams_staged").get<std::vector<bool>>();
  return state;
}

AudioExtractStageState run_audio_extract_stage(BuildPipelineContext& context) {
  const svp::audio::AudioStagePlan audio_plan = plan_audio_stage(context);
  nlohmann::json audio_json = svp::audio::audio_stage_plan_to_json(audio_plan);
  emit_stage_started(context, ProgressStageId::audio_extract);
  const svp::audio::AudioExtractionRun extraction_run =
      svp::audio::execute_audio_extraction_plan(audio_plan.extraction_plan,
                                                context.staging_dir,
                                                !context.options.verbose);
  nlohmann::json extraction_run_json =
      svp::audio::audio_extraction_run_to_json(extraction_run);
  const svp::audio::VadExecutionBoundary vad_boundary =
      svp::audio::build_vad_execution_boundary(audio_plan.vad_task_plan,
                                               extraction_run.analysis_audio_written,
                                               extraction_run.waveform_written,
                                               context.model_runtime_available);
  const svp::audio::VadExecutionBoundary executed_boundary =
      svp::audio::execute_vad_boundary(vad_boundary, context.staging_dir,
                                       context.thread_plan.speech_activity);
  emit_stage_completed(context, ProgressStageId::audio_extract);

  audio_json["audio_extraction"]["execution"] = extraction_run_json;
  audio_json["audio_extraction"]["extraction_run"] =
      extraction_run.extraction_run;
  audio_json["audio_extraction"]["original_streams_written"] =
      extraction_run.original_streams_written;
  audio_json["audio_extraction"]["microphone_analysis_streams_written"] =
      extraction_run.microphone_analysis_streams_written;
  audio_json["audio_extraction"]["analysis_audio_written"] =
      extraction_run.analysis_audio_written;
  audio_json["audio_extraction"]["audio_absence_written"] =
      extraction_run.audio_absence_written;
  audio_json["audio_extraction"]["waveform_written"] =
      extraction_run.waveform_written;
  audio_json["audio_extraction"]["loudness_written"] =
      extraction_run.loudness_written;
  audio_json["audio_extraction"]["spectrum_written"] =
      extraction_run.spectrum_written;
  audio_json["audio_extraction"]["signal_health_written"] =
      extraction_run.signal_health_written;
  audio_json["audio_extraction"]["processor_provenance_written"] =
      extraction_run.processor_provenance_written;
  for (const std::string& blocker : extraction_run.blockers) {
    audio_json["blockers"].push_back(blocker);
  }
  for (const std::string& blocker : executed_boundary.blockers) {
    if (std::find(audio_json["blockers"].begin(), audio_json["blockers"].end(), blocker) == audio_json["blockers"].end()) {
      audio_json["blockers"].push_back(blocker);
    }
  }
  audio_json["vad_execution_boundary"] =
      svp::audio::vad_execution_boundary_to_json(executed_boundary);

  AudioExtractStageState state;
  state.audio_json = std::move(audio_json);
  state.analysis_audio_written = extraction_run.analysis_audio_written;
  for (const auto& microphone : extraction_run.microphone_analysis_streams) {
    state.microphone_streams_staged.push_back(microphone.success);
  }
  return state;
}

std::optional<AudioStageExit> run_audio_transcribe_stage(
    BuildPipelineContext& context, const AudioExtractStageState& extracted,
    const engine::AudioWorkDispatch* dispatch,
    svp::vision::EmbeddingGenerationResult* voice_embeddings) {
  const svp::audio::AudioStagePlan audio_plan = plan_audio_stage(context);
  nlohmann::json audio_json = extracted.audio_json;

  std::int64_t media_duration_us = 0;
  if (context.plan.probe.container_timing.has_value() &&
      context.plan.probe.container_timing->duration_pts.has_value()) {
    media_duration_us = svp::media::pts_to_microseconds(
        *context.plan.probe.container_timing->duration_pts,
        context.plan.probe.container_timing->timebase);
  } else {
    if (audio_plan.extraction_plan.analysis_audio.timeline_duration_us.has_value()) {
      media_duration_us =
          *audio_plan.extraction_plan.analysis_audio.timeline_duration_us;
    }
    for (const auto& microphone :
         audio_plan.extraction_plan.microphone_analysis_streams) {
      if (microphone.timeline_duration_us.has_value()) {
        media_duration_us =
            std::max(media_duration_us, *microphone.timeline_duration_us);
      }
    }
  }

  const std::filesystem::path model_cache_root =
      context.options.model_cache_dir.empty()
          ? std::filesystem::path{}
          : std::filesystem::path(context.options.model_cache_dir);

  const bool asr_model_available =
      svp::audio::check_asr_model_in_cache(
          svp::models::kWhisperSmallEnglishModelId, model_cache_root);

  const bool asr_model_verified =
      asr_model_available &&
      svp::audio::verify_asr_model_files(
          svp::models::kWhisperSmallEnglishModelId, model_cache_root);
  const bool asr_runtime_available =
      svp::audio::is_whisper_runtime_available();

  emit_stage_started(context, ProgressStageId::asr);
  const bool microphone_stream_mode =
      audio_plan.extraction_plan.microphone_analysis_streams.size() > 1;
  svp::audio::AsrExecutionBoundary executed_asr_boundary;
  nlohmann::json microphone_asr_json = nlohmann::json::array();
  if (microphone_stream_mode) {
    bool microphone_diarization_started = false;
    MicrophoneAsrStageResult microphone_result = run_microphone_asr_stage(
        audio_plan.extraction_plan, extracted.microphone_streams_staged,
        media_duration_us,
        asr_runtime_available, asr_model_available, asr_model_verified,
        context.staging_dir, model_cache_root, context.thread_plan,
        [&context](std::size_t current, std::size_t total) {
          emit_stage_progress(context, ProgressStageId::asr,
                              static_cast<std::uint64_t>(current),
                              static_cast<std::uint64_t>(total), "chunks");
        },
        {
            [&context, &microphone_diarization_started]() {
              emit_stage_completed(context, ProgressStageId::asr);
              emit_stage_started(context, ProgressStageId::diarization);
              microphone_diarization_started = true;
            },
            [&context](std::size_t current, std::size_t total) {
              emit_stage_progress(
                  context, ProgressStageId::diarization,
                  static_cast<std::uint64_t>(current),
                  static_cast<std::uint64_t>(total), "chunks");
            },
        },
        dispatch);
    executed_asr_boundary = std::move(microphone_result.boundary);
    microphone_asr_json = std::move(microphone_result.stream_results);
    if (!microphone_result.processor_record.empty()) {
      write_stage_processor_fragment(context.staging_dir,
                                     processor_fragment::kAudioTranscribe,
                                     {microphone_result.processor_record});
    }
    if (!microphone_result.reconciliation.empty()) {
      audio_json["microphone_transcript_reconciliation"] =
          std::move(microphone_result.reconciliation);
    }
    if (microphone_diarization_started) {
      emit_stage_completed(context, ProgressStageId::diarization);
    } else {
      emit_stage_completed(context, ProgressStageId::asr);
    }
  } else {
    const svp::audio::AsrChunkPlanResult asr_chunk_plan =
        svp::audio::build_asr_chunk_plan(media_duration_us);
    const svp::audio::AsrExecutionBoundary asr_boundary =
        svp::audio::build_asr_execution_boundary(
            asr_chunk_plan, extracted.analysis_audio_written,
            asr_runtime_available, asr_model_available,
            asr_model_verified);
    executed_asr_boundary = svp::audio::execute_asr_boundary(
        asr_boundary, context.staging_dir, model_cache_root,
        svp::audio::whisper_runtime_threads(context.thread_plan),
        [&context](std::size_t current, std::size_t total) {
          if (total > 0) {
            emit_stage_progress(context, ProgressStageId::asr,
                                static_cast<std::uint64_t>(current),
                                static_cast<std::uint64_t>(total), "chunks");
          }
        },
        engine::single_asr_chunk_dispatch(dispatch));
    svp::audio::release_whisper_cpp_model();
    svp::audio::release_phoneme_aligner();
  }
  svp::audio::detect_speech_of_wordless_transcript(
      executed_asr_boundary, context.staging_dir, model_cache_root,
      context.thread_plan.whisper.vad);
  if (executed_asr_boundary.speech_regions.has_value()) {
    write_stage_processor_fragment(
        context.staging_dir, processor_fragment::kSpeechRegions,
        {svp::audio::speech_region_processor_record(executed_asr_boundary)});
  }
  if (!microphone_stream_mode) {
    emit_stage_completed(context, ProgressStageId::asr);
  }

  if (executed_asr_boundary.words_dropped_at_chunk_end > 0) {
    std::cerr << "svp-builder: transcript: dropped "
              << executed_asr_boundary.words_dropped_at_chunk_end
              << " word(s) without audio of their own from the ends of decoded "
                 "chunks; an overlapping next chunk may still supply them\n";
  }

  audio_json["microphone_asr"] = std::move(microphone_asr_json);

  if (microphone_stream_mode) {
    const svp::audio::TranscriptWriteResult transcript_result =
        svp::audio::write_transcript_artifacts(executed_asr_boundary,
                                               context.staging_dir);
    audio_json["asr_chunk_plan"] =
        svp::audio::asr_chunk_plan_to_json(executed_asr_boundary.chunk_plan);
    audio_json["asr_execution_boundary"] =
        svp::audio::asr_execution_boundary_to_json(executed_asr_boundary);
    audio_json["transcript_write_result"] =
        svp::audio::transcript_write_result_to_json(transcript_result);
    for (const std::string& blocker : executed_asr_boundary.blockers) {
      audio_json["blockers"].push_back(blocker);
    }
    context.output["audio_foundation"] = std::move(audio_json);
    VoiceEmbeddingInputs voice_inputs;
    for (const auto& microphone : audio_plan.extraction_plan.microphone_analysis_streams) {
      voice_inputs.microphone_stream_audio_refs[microphone.selected_source_audio_stream_id] =
          microphone.output_ref;
    }
    return run_voice_embedding(context, model_cache_root, voice_inputs, voice_embeddings);
  }

  // Diarization boundary: check for diarization model in cache.
  // If unavailable, honest fallback one-speaker segment is produced.
  // When force_single_speaker is set, skip all Sherpa checks and execution.
  const bool diar_model_available =
      context.options.force_single_speaker ||
      svp::audio::check_diarization_model_in_cache(
          svp::models::kSherpaOnnxDiarizationModelId, model_cache_root);
  const bool diar_model_verified =
      context.options.force_single_speaker ||
      (diar_model_available &&
       svp::audio::verify_diarization_model_files(
           svp::models::kSherpaOnnxDiarizationModelId, model_cache_root));

  svp::audio::DiarizationExecutionBoundary diar_boundary =
      svp::audio::build_diarization_boundary(
          extracted.analysis_audio_written,
          context.model_runtime_available,
          diar_model_available,
          diar_model_verified,
          media_duration_us);
  emit_stage_started(context, ProgressStageId::diarization);
  // Check sherpa-onnx availability AFTER ASR has loaded its models.
  // Loading sherpa's dylib (which bundles its own onnxruntime) before
  // ASR model loading corrupts the ONNX schema registry.
  // Skip Sherpa availability check entirely when force_single_speaker is set.
  if (!context.options.force_single_speaker &&
      !svp::audio::is_sherpa_diarization_available() &&
      !context.options.allow_fallback_diarization) {
    std::cerr << "\n  ERROR: sherpa-onnx C API library not found.\n"
              << "  Diarization cannot run. Speaker detection will NOT be performed.\n\n"
              << "  To fix:\n"
              << "    pip3 install sherpa-onnx\n"
              << "  Or set SHERPA_ONNX_LIB_PATH to the library path.\n"
              << "  Or use --sherpa-lib <path> to specify it explicitly.\n\n"
              << "  To proceed WITHOUT diarization (NOT RECOMMENDED):\n"
              << "    --allow-fallback-diarization\n\n"
              << "  Or to skip diarization intentionally (speaker voice embeddings also\n"
              << "  need sherpa-onnx, so leave them out too):\n"
              << "    --force-single-speaker "
              << svp::package::kVoiceEmbeddingsSwitch.flag << "=off\n\n";
    return stop_without_diarization(
        context, "diarization cannot run: the sherpa-onnx C API library was not found");
  }
  if (!context.options.force_single_speaker &&
      context.options.allow_fallback_diarization &&
      !svp::audio::is_sherpa_diarization_available()) {
    std::cerr << "  WARNING: --allow-fallback-diarization is active. "
              << "sherpa-onnx is not available. "
              << "Speaker data will be FABRICATED FALLBACK, not real.\n";
    emit_warning(context, ProgressStageId::diarization,
                 "Fallback diarization active; sherpa-onnx not available. "
                 "Speaker data is fabricated fallback, not real.");
  }

  diar_boundary = svp::audio::execute_diarization_boundary(
      std::move(diar_boundary), context.staging_dir, model_cache_root,
      context.thread_plan.sherpa,
      context.options.allow_fallback_diarization,
      context.options.force_single_speaker,
      executed_asr_boundary.reconciled_words,
      [&context](std::size_t current, std::size_t total) {
        if (total > 0) {
          emit_stage_progress(
              context, ProgressStageId::diarization,
              static_cast<std::uint64_t>(current),
              static_cast<std::uint64_t>(total), "chunks");
        }
      },
      engine::single_diarization_window_dispatch(dispatch));

  if (context.stage_plan.run_audio &&
      diar_boundary.diarization_status == svp::audio::DiarizationStatus::unavailable &&
      !context.options.allow_fallback_diarization &&
      !context.options.force_single_speaker) {
    std::cerr << "\n  ERROR: Diarization is unavailable. Speaker detection will NOT be performed.\n"
              << "  Cause:";
    for (const auto& blocker : diar_boundary.blockers) {
      std::cerr << "\n    - " << blocker;
    }
    std::cerr << "\n\n  To fix:\n"
              << "    pip3 install sherpa-onnx\n"
              << "    Ensure the diarization model is in the model cache.\n"
              << "    Ensure analysis audio was extracted successfully.\n\n"
              << "  To proceed WITHOUT diarization (NOT RECOMMENDED):\n"
              << "    --allow-fallback-diarization\n\n";
    const std::string causes = blocker_summary(diar_boundary.blockers);
    return stop_without_diarization(
        context, "diarization is unavailable" + (causes.empty() ? "" : ": " + causes));
  }
  emit_stage_completed(context, ProgressStageId::diarization);

  // Serialize diarization boundary before moving segments out.
  audio_json["diarization_execution_boundary"] =
      svp::audio::diarization_execution_boundary_to_json(diar_boundary);

  // Feed diarization results into the ASR boundary so transcript
  // artifacts carry diarization status and speaker segments.
  svp::audio::AsrExecutionBoundary asr_with_diar = executed_asr_boundary;
  asr_with_diar.diarization_status =
      svp::audio::diarization_status_to_string(diar_boundary.diarization_status);
  asr_with_diar.diarization_blockers = diar_boundary.blockers;
  if (diar_boundary.diarization_status == svp::audio::DiarizationStatus::user_declared_single_speaker) {
    asr_with_diar.one_speaker_mode = true;
    asr_with_diar.speaker_count = 1;
    asr_with_diar.diarization_note =
        "User requested single-speaker mode; diarization was intentionally skipped.";
  } else if (diar_boundary.diarization_status == svp::audio::DiarizationStatus::fallback_one_speaker) {
    asr_with_diar.one_speaker_mode = true;
    asr_with_diar.speaker_count = 1;
    if (!diar_boundary.blockers.empty()) {
      std::string note = "One-speaker fallback used (";
      for (std::size_t i = 0; i < diar_boundary.blockers.size(); ++i) {
        if (i > 0) note += "; ";
        note += diar_boundary.blockers[i];
      }
      note += "). This is not speaker recognition.";
      asr_with_diar.diarization_note = std::move(note);
    } else {
      asr_with_diar.diarization_note =
          "One-speaker fallback used. This is not speaker recognition.";
    }
  } else if (diar_boundary.diarization_status == svp::audio::DiarizationStatus::ran) {
    asr_with_diar.one_speaker_mode = false;
    asr_with_diar.speaker_count = diar_boundary.speaker_count;
  } else {
    if (!diar_boundary.blockers.empty()) {
      std::string note = "Diarization did not run (";
      for (std::size_t i = 0; i < diar_boundary.blockers.size(); ++i) {
        if (i > 0) note += "; ";
        note += diar_boundary.blockers[i];
      }
      note += ").";
      asr_with_diar.diarization_note = std::move(note);
    }
  }
  // Each final track's package speaker: the boundary converts the result's
  // segments one for one, in order.
  VoiceEmbeddingInputs voice_inputs;
  if (diar_boundary.diarization_status == svp::audio::DiarizationStatus::ran) {
    const auto& tracks = diar_boundary.raw_diar_result.segments;
    for (std::size_t i = 0; i < tracks.size() && i < diar_boundary.speaker_segments.size(); ++i) {
      voice_inputs.track_speaker_ids[tracks[i].speaker_id] =
          diar_boundary.speaker_segments[i].speaker_id;
    }
    voice_inputs.observations = &diar_boundary.raw_diar_result.voice_observations;
  }
  asr_with_diar.speaker_segments = std::move(diar_boundary.speaker_segments);
  asr_with_diar.word_speaker_assignments =
      std::move(diar_boundary.word_speaker_assignments);

  const svp::audio::TranscriptWriteResult transcript_result =
      svp::audio::write_transcript_artifacts(asr_with_diar, context.staging_dir);

  audio_json["asr_chunk_plan"] =
      svp::audio::asr_chunk_plan_to_json(asr_with_diar.chunk_plan);
  audio_json["asr_execution_boundary"] =
      svp::audio::asr_execution_boundary_to_json(asr_with_diar);
  audio_json["transcript_write_result"] =
      svp::audio::transcript_write_result_to_json(transcript_result);
  for (const std::string& blocker : asr_with_diar.blockers) {
    if (std::find(audio_json["blockers"].begin(), audio_json["blockers"].end(),
                  blocker) == audio_json["blockers"].end()) {
      audio_json["blockers"].push_back(blocker);
    }
  }
  for (const std::string& blocker : diar_boundary.blockers) {
    if (std::find(audio_json["blockers"].begin(), audio_json["blockers"].end(),
                  blocker) == audio_json["blockers"].end()) {
      audio_json["blockers"].push_back(blocker);
    }
  }

  context.output["audio_foundation"] = audio_json;
  return run_voice_embedding(context, model_cache_root, voice_inputs, voice_embeddings);
}

}  // namespace svp::builder
