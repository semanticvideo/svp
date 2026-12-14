#include "embedding_kind_rules.hpp"

#include <array>
#include <stdexcept>

namespace svp::validation {
namespace {

using svp::package::EmbeddingInputKind;

constexpr std::array kRules{
    EmbeddingKindRule{EmbeddingInputKind::transcript_chunk,
                      EmbeddingCoverageCategory::transcript_chunk, "text",
                      "transcript/chunks.jsonl", "id", "embedding_ref"},
    EmbeddingKindRule{EmbeddingInputKind::text_observation,
                      EmbeddingCoverageCategory::visible_text, "text",
                      "text/text_regions.jsonl", "text_region_id", ""},
    EmbeddingKindRule{EmbeddingInputKind::shot_keyframe, EmbeddingCoverageCategory::shot_keyframe,
                      "vision", "timeline/shots.jsonl", "id", ""},
    EmbeddingKindRule{EmbeddingInputKind::scene_transcript_window,
                      EmbeddingCoverageCategory::scene_text, "text", "timeline/scenes.jsonl",
                      "id", "text_embedding_ref"},
    EmbeddingKindRule{EmbeddingInputKind::scene_visual, EmbeddingCoverageCategory::scene_visual,
                      "vision", "timeline/scenes.jsonl", "id", "visual_embedding_ref"},
    EmbeddingKindRule{EmbeddingInputKind::entity_primary_crop,
                      EmbeddingCoverageCategory::entity_primary_crop, "vision",
                      "entities/entities.jsonl", "id", "primary_embedding_ref"},
    EmbeddingKindRule{EmbeddingInputKind::speaker_voice, EmbeddingCoverageCategory::speaker_voice,
                      "voice", "transcript/speakers.jsonl", "id", "embedding_ref"},
    EmbeddingKindRule{EmbeddingInputKind::speaker_voice_observation,
                      EmbeddingCoverageCategory::speaker_voice, "voice",
                      "transcript/speaker_voice_observations.jsonl", "id", "embedding_ref"},
};

}  // namespace

std::span<const EmbeddingKindRule> embedding_kind_rules() {
  return kRules;
}

const EmbeddingKindRule& embedding_kind_rule(EmbeddingInputKind kind) {
  for (const auto& rule : kRules) {
    if (rule.kind == kind) {
      return rule;
    }
  }
  throw std::logic_error("embedding input kind has no rule");
}

}  // namespace svp::validation
