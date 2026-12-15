#include "svp/package/embedding_input_kind.hpp"

#include <array>

namespace svp::package {
namespace {

constexpr std::array kInputKinds{
    EmbeddingInputKind::transcript_chunk,
    EmbeddingInputKind::text_observation,
    EmbeddingInputKind::shot_keyframe,
    EmbeddingInputKind::scene_transcript_window,
    EmbeddingInputKind::scene_visual,
    EmbeddingInputKind::entity_primary_crop,
    EmbeddingInputKind::speaker_voice,
    EmbeddingInputKind::speaker_voice_observation,
};

}  // namespace

std::string_view embedding_input_kind_name(EmbeddingInputKind kind) {
  switch (kind) {
    case EmbeddingInputKind::text_observation: return "text_observation";
    case EmbeddingInputKind::shot_keyframe: return "shot_keyframe";
    case EmbeddingInputKind::transcript_chunk: return "transcript_chunk";
    case EmbeddingInputKind::scene_transcript_window: return "scene_transcript_window";
    case EmbeddingInputKind::scene_visual: return "scene_visual";
    case EmbeddingInputKind::entity_primary_crop: return "entity_primary_crop";
    case EmbeddingInputKind::speaker_voice: return "speaker_voice";
    case EmbeddingInputKind::speaker_voice_observation: return "speaker_voice_observation";
  }
  return {};
}

bool embedding_input_kind_is_point(EmbeddingInputKind kind) {
  return kind == EmbeddingInputKind::shot_keyframe ||
         kind == EmbeddingInputKind::entity_primary_crop;
}

std::optional<EmbeddingInputKind> parse_embedding_input_kind(std::string_view name) {
  for (const EmbeddingInputKind kind : kInputKinds) {
    if (embedding_input_kind_name(kind) == name) {
      return kind;
    }
  }
  return std::nullopt;
}

}  // namespace svp::package
