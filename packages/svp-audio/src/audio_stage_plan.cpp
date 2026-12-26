#include "svp/audio/audio_stage_plan.hpp"

#include <nlohmann/json.hpp>

namespace svp::audio {
namespace {

std::vector<std::string> required_audio_outputs() {
  return {
      "media/audio/original_stream_NNN.flac",
      "media/audio/analysis_mono_16k.wav",
      "media/audio/waveform.jsonl",
      "media/audio/loudness.jsonl",
      "media/audio/loudness_summary.json",
      "media/audio/spectrum.jsonl",
      "media/audio/spectrum_summary.json",
      "media/audio/signal_health.jsonl",
      "media/audio/signal_health_summary.json",
      "media/audio/audio_absence.json",
      "transcript/speech_regions.jsonl",
      "transcript/transcript.json",
      "transcript/words.jsonl",
      "transcript/speakers.jsonl",
      "transcript/speaker_segments.jsonl",
      "provenance/processors.jsonl",
  };
}

}  // namespace

AudioStagePlan build_audio_stage_plan(const std::filesystem::path& source_path,
                                      const svp::media::MediaProbe& probe,
                                      bool ffmpeg_audio_extraction_available,
                                      const std::filesystem::path& ffmpeg_path,
                                      bool model_runtime_available,
                                      const std::filesystem::path& ffprobe_path) {
  AudioStagePlan plan;
  plan.source_path = source_path;
  plan.source_audio_present = !probe.audio_streams.empty();
  plan.extraction_plan =
      build_audio_extraction_plan(source_path,
                                  probe,
                                  ffmpeg_audio_extraction_available,
                                  ffmpeg_path,
                                  ffprobe_path);
  plan.selected_audio_stream_id =
      plan.extraction_plan.microphone_analysis_streams.size() > 1
          ? "camera_microphone_streams"
          : plan.extraction_plan.analysis_audio.selected_source_audio_stream_id;
  plan.vad_task_plan = build_vad_task_plan(probe, std::nullopt, model_runtime_available);
  plan.vad_execution_boundary =
      build_vad_execution_boundary(plan.vad_task_plan, false, false, model_runtime_available);

  plan.required_outputs = required_audio_outputs();
  plan.pending_processors = {
      "ffmpeg_audio_extraction",
      "waveform_envelope",
      "loudness_ebur128",
      "spectrum_octave_bands",
      "signal_health",
      "silero_vad_onnx",
      "whispercpp_transcription",
      "sherpa_onnx_diarization",
      "speaker_word_assignment",
  };

  if (!ffmpeg_audio_extraction_available) {
    plan.blockers.push_back(
        "FFmpeg audio extraction executable/library was not verified for this skeleton run");
  }
  plan.blockers.insert(plan.blockers.end(),
                       plan.extraction_plan.blockers.begin(),
                       plan.extraction_plan.blockers.end());
  plan.blockers.insert(plan.blockers.end(),
                       plan.vad_task_plan.blockers.begin(),
                       plan.vad_task_plan.blockers.end());
  if (!model_runtime_available) {
    plan.blockers.push_back("VAD model runtime is not wired in this foundation pass");
  }
  return plan;
}

nlohmann::json audio_stage_plan_to_json(const AudioStagePlan& plan) {
  return {
      {"source_path", plan.source_path.string()},
      {"source_audio_present", plan.source_audio_present},
      {"selected_audio_stream_id", plan.selected_audio_stream_id},
      {"audio_extraction", audio_extraction_plan_to_json(plan.extraction_plan)},
      {"vad_task_plan", vad_task_plan_to_json(plan.vad_task_plan)},
      {"vad_execution_boundary",
       vad_execution_boundary_to_json(plan.vad_execution_boundary)},
      {"required_outputs", plan.required_outputs},
      {"pending_processors", plan.pending_processors},
      {"blockers", plan.blockers},
      {"transcription_run", false},
      {"diarization_run", false},
      {"valid_svp_package_written", false},
  };
}

}  // namespace svp::audio
