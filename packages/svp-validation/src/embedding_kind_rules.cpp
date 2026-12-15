#include "embedding_kind_rules.hpp"

#include <array>
#include <stdexcept>

namespace svp::validation {
namespace {

using svp::package::EmbeddingInputKind;

// The reference embedding contracts RC2 §16.2.2 pins per input kind; each is
// a preprocessing_id of the reference model set (§5.10).
constexpr std::string_view kTextSearchContract = "nomic_text_v1_5_search_v1";
constexpr std::string_view kFrameStretchContract = "nomic_vision_v1_5_frame_stretch_v1";
constexpr std::string_view kCropFitContract = "nomic_vision_v1_5_crop_fit_v1";
constexpr std::string_view kVoicePcmContract = "sherpa_eres2net_pcm16k_v1";

constexpr std::array kRules{
    EmbeddingKindRule{EmbeddingInputKind::transcript_chunk, "text", "transcript/chunks.jsonl",
                      "id", "embedding_ref", kTextSearchContract},
    EmbeddingKindRule{EmbeddingInputKind::text_observation, "text", "text/text_regions.jsonl",
                      "text_region_id", "", kTextSearchContract},
    EmbeddingKindRule{EmbeddingInputKind::shot_keyframe, "vision", "timeline/shots.jsonl", "id",
                      "", kFrameStretchContract},
    EmbeddingKindRule{EmbeddingInputKind::scene_transcript_window, "text", "timeline/scenes.jsonl",
                      "id", "text_embedding_ref", kTextSearchContract},
    EmbeddingKindRule{EmbeddingInputKind::scene_visual, "vision", "timeline/scenes.jsonl", "id",
                      "visual_embedding_ref", kFrameStretchContract},
    EmbeddingKindRule{EmbeddingInputKind::entity_primary_crop, "vision", "entities/entities.jsonl",
                      "id", "primary_embedding_ref", kCropFitContract},
    EmbeddingKindRule{EmbeddingInputKind::speaker_voice, "voice", "transcript/speakers.jsonl", "id",
                      "embedding_ref", kVoicePcmContract},
    EmbeddingKindRule{EmbeddingInputKind::speaker_voice_observation, "voice",
                      "transcript/speaker_voice_observations.jsonl", "id", "embedding_ref",
                      kVoicePcmContract},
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
