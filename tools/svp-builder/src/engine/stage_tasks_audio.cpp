#include "audio_stage.hpp"
#include "embedding_categories/speaker_voice_embedding_producer.hpp"
#include "engine/produced_embeddings_codec.hpp"
#include "engine/stage_tasks.hpp"

namespace svp::builder::engine {
namespace {

constexpr const char* kAudioExtractState = "audio_extract";

}  // namespace

StageStates run_audio_extract_task(const StageTaskEnvironment& environment) {
  StageTaskContext task(environment);
  const AudioExtractStageState extracted = run_audio_extract_stage(task.context());
  StageStates states;
  states[kAudioExtractState] =
      json_state_bytes(audio_extract_stage_state_to_json(extracted));
  return states;
}

StageStates run_audio_transcribe_task(const StageTaskEnvironment& environment) {
  StageTaskContext task(environment);
  const AudioExtractStageState extracted = audio_extract_stage_state_from_json(
      environment.results.json_state(stage_task_id(StageTaskKind::audio_extract),
                                     kAudioExtractState));
  svp::vision::EmbeddingGenerationResult voice;
  if (const std::optional<AudioStageExit> exit = run_audio_transcribe_stage(
          task.context(), extracted, environment.audio_dispatch, &voice)) {
    throw StageExitError(exit->exit_code, exit->reason);
  }
  StageStates states;
  states[state_name::kFoundation] = json_state_bytes(task.output());
  // The voice vectors for the package embedding join; empty when voice
  // embedding did not run.
  ProducedEmbeddingStates produced = encode_produced_embeddings(voice);
  states[kSpeakerVoiceEmbeddingsState] = json_state_bytes(produced.metadata);
  states[kSpeakerVoiceEmbeddingVectorsState] = std::move(produced.vectors);
  return states;
}

}  // namespace svp::builder::engine
