// Owned by Wave 2 area E (#223 speaker voice).
#include "embedding_categories/speaker_voice_embedding_producer.hpp"

#include "embedding_required_sources.hpp"
#include "engine/produced_embeddings_codec.hpp"
#include "engine/stage_task_environment.hpp"
#include "engine/stage_task_plan.hpp"

#include "svp/audio/speaker_voice_embedding.hpp"
#include "svp/package/speaker_voice_embedding_references.hpp"

#include <array>
#include <span>
#include <stdexcept>

namespace svp::builder {
namespace {

using svp::package::EmbeddingCoverageCategory;

constexpr std::array kCategories{EmbeddingCoverageCategory::speaker_voice};

constexpr std::array<std::string_view, 2> kOwnerEntries{
    svp::audio::kSpeakersEntry, svp::audio::kSpeakerVoiceObservationsEntry};

// The ID of a record whose voice status is embedded: each needs one vector.
std::optional<std::string> embedded_speaker(const nlohmann::json& speaker) {
  const auto voice = speaker.find("voice_embedding");
  if (voice == speaker.end() || !voice->is_object() ||
      embedding_source_string_field(*voice, "status") != "embedded") {
    return std::nullopt;
  }
  return embedding_source_string_field(speaker, "id");
}

std::optional<std::string> embedded_observation(const nlohmann::json& observation) {
  if (embedding_source_string_field(observation, "status") != "embedded") {
    return std::nullopt;
  }
  return embedding_source_string_field(observation, "id");
}

std::vector<std::string> required_sources(EmbeddingCoverageCategory category,
                                          const std::filesystem::path& staging_dir) {
  if (category != EmbeddingCoverageCategory::speaker_voice) {
    throw std::logic_error("the speaker voice unit does not cover this embedding category");
  }
  std::vector<std::string> sources =
      collect_embedding_source_ids(staging_dir, svp::audio::kSpeakersEntry, embedded_speaker);
  const std::vector<std::string> observations = collect_embedding_source_ids(
      staging_dir, svp::audio::kSpeakerVoiceObservationsEntry, embedded_observation);
  sources.insert(sources.end(), observations.begin(), observations.end());
  return sources;
}

// The vectors the audio transcription task committed. Outside the task
// engine there are none, and the coverage check then names any speaker that
// required one.
svp::vision::EmbeddingGenerationResult produce(const EmbeddingJoinInputs& inputs) {
  if (inputs.environment == nullptr) {
    return {};
  }
  const engine::CommittedStageResults& results = inputs.environment->results;
  const std::string_view audio = engine::stage_task_id(engine::StageTaskKind::audio_transcribe);
  if (!results.has_state(audio, kSpeakerVoiceEmbeddingsState) ||
      !results.has_state(audio, kSpeakerVoiceEmbeddingVectorsState)) {
    throw std::runtime_error("the audio transcription task committed no voice embedding states");
  }
  const std::vector<std::byte> vectors = results.state(audio, kSpeakerVoiceEmbeddingVectorsState);
  return engine::decode_produced_embeddings(
      results.json_state(audio, kSpeakerVoiceEmbeddingsState), std::span<const std::byte>(vectors));
}

}  // namespace

EmbeddingCategoryProducer speaker_voice_embedding_producer() {
  return {.categories = kCategories,
          .required_sources = required_sources,
          .produce = produce,
          .apply_references = svp::package::apply_speaker_voice_embedding_references,
          .owner_entries = kOwnerEntries};
}

}  // namespace svp::builder
