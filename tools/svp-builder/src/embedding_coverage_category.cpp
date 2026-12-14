#include "embedding_coverage_category.hpp"

#include <array>
#include <stdexcept>

namespace svp::builder {
namespace {

using svp::package::EmbeddingInputKind;
using Category = EmbeddingCoverageCategory;

constexpr std::array kCategories{
    Category::transcript_chunk, Category::visible_text,  Category::shot_keyframe,
    Category::scene_text,       Category::scene_visual,  Category::entity_primary_crop,
    Category::speaker_voice,
};

constexpr std::array kTranscriptChunkKinds{EmbeddingInputKind::transcript_chunk};
constexpr std::array kVisibleTextKinds{EmbeddingInputKind::text_observation};
constexpr std::array kShotKeyframeKinds{EmbeddingInputKind::shot_keyframe};
constexpr std::array kSceneTextKinds{EmbeddingInputKind::scene_transcript_window};
constexpr std::array kSceneVisualKinds{EmbeddingInputKind::scene_visual};
constexpr std::array kEntityPrimaryCropKinds{EmbeddingInputKind::entity_primary_crop};
constexpr std::array kSpeakerVoiceKinds{EmbeddingInputKind::speaker_voice,
                                        EmbeddingInputKind::speaker_voice_observation};

// The holder member of the category's switch; null when it has none.
bool CapabilitySwitches::*switch_member(Category category) {
  switch (category) {
    case Category::transcript_chunk: return &CapabilitySwitches::transcript_chunk_embeddings;
    case Category::scene_text:
    case Category::scene_visual: return &CapabilitySwitches::scene_embeddings;
    case Category::entity_primary_crop: return &CapabilitySwitches::entity_crop_embeddings;
    case Category::speaker_voice: return &CapabilitySwitches::voice_embeddings;
    case Category::visible_text:
    case Category::shot_keyframe: return nullptr;
  }
  throw std::logic_error("unknown embedding coverage category");
}

}  // namespace

std::span<const EmbeddingCoverageCategory> embedding_coverage_categories() {
  return kCategories;
}

std::string_view embedding_coverage_category_name(EmbeddingCoverageCategory category) {
  switch (category) {
    case Category::transcript_chunk: return "transcript_chunk";
    case Category::visible_text: return "visible_text";
    case Category::shot_keyframe: return "shot_keyframe";
    case Category::scene_text: return "scene_text";
    case Category::scene_visual: return "scene_visual";
    case Category::entity_primary_crop: return "entity_primary_crop";
    case Category::speaker_voice: return "speaker_voice";
  }
  throw std::logic_error("unknown embedding coverage category");
}

std::span<const EmbeddingInputKind> embedding_coverage_input_kinds(
    EmbeddingCoverageCategory category) {
  switch (category) {
    case Category::transcript_chunk: return kTranscriptChunkKinds;
    case Category::visible_text: return kVisibleTextKinds;
    case Category::shot_keyframe: return kShotKeyframeKinds;
    case Category::scene_text: return kSceneTextKinds;
    case Category::scene_visual: return kSceneVisualKinds;
    case Category::entity_primary_crop: return kEntityPrimaryCropKinds;
    case Category::speaker_voice: return kSpeakerVoiceKinds;
  }
  throw std::logic_error("unknown embedding coverage category");
}

EmbeddingCoverageCategory embedding_coverage_category_of(EmbeddingInputKind kind) {
  for (const Category category : kCategories) {
    for (const EmbeddingInputKind covered : embedding_coverage_input_kinds(category)) {
      if (covered == kind) {
        return category;
      }
    }
  }
  throw std::logic_error("embedding input kind has no coverage category");
}

std::optional<CapabilitySwitchField> embedding_coverage_switch(
    EmbeddingCoverageCategory category) {
  bool CapabilitySwitches::*const member = switch_member(category);
  if (member == nullptr) {
    return std::nullopt;
  }
  for (const CapabilitySwitchField& field : capability_switch_fields()) {
    if (field.member == member) {
      return field;
    }
  }
  throw std::logic_error("embedding coverage switch is not a capability switch");
}

bool embedding_coverage_category_enabled(EmbeddingCoverageCategory category,
                                         const CapabilitySwitches& switches) {
  bool CapabilitySwitches::*const member = switch_member(category);
  return member == nullptr || switches.*member;
}

}  // namespace svp::builder
