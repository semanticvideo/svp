#include "svp/package/embedding_coverage_category.hpp"

#include "entity_primary_crop_embedding_activation.hpp"
#include "scene_embedding_activation.hpp"
#include "speaker_voice_embedding_activation.hpp"
#include "transcript_chunk_embedding_activation.hpp"

#include <array>
#include <stdexcept>

namespace svp::package {
namespace {

using Category = EmbeddingCoverageCategory;
using Kind = EmbeddingInputKind;

constexpr std::array kTranscriptChunkKinds{Kind::transcript_chunk};
constexpr std::array kVisibleTextKinds{Kind::text_observation};
constexpr std::array kShotKeyframeKinds{Kind::shot_keyframe};
constexpr std::array kSceneTextKinds{Kind::scene_transcript_window};
constexpr std::array kSceneVisualKinds{Kind::scene_visual};
constexpr std::array kEntityPrimaryCropKinds{Kind::entity_primary_crop};
constexpr std::array kSpeakerVoiceKinds{Kind::speaker_voice, Kind::speaker_voice_observation};

// Active: the vision lane's text observation and shot keyframe producer.
// Every other category reads its flag from its own activation file and
// becomes active there when its producer lands.
const std::array kCategories{
    EmbeddingCoverageCategoryInfo{Category::transcript_chunk, "transcript_chunk",
                                  kTranscriptChunkKinds, kTranscriptChunkEmbeddingsSwitch,
                                  detail::kTranscriptChunkEmbeddingsActive},
    EmbeddingCoverageCategoryInfo{Category::visible_text, "visible_text", kVisibleTextKinds,
                                  std::nullopt, true},
    EmbeddingCoverageCategoryInfo{Category::shot_keyframe, "shot_keyframe", kShotKeyframeKinds,
                                  std::nullopt, true},
    EmbeddingCoverageCategoryInfo{Category::scene_text, "scene_text", kSceneTextKinds,
                                  kSceneEmbeddingsSwitch, detail::kSceneEmbeddingsActive},
    EmbeddingCoverageCategoryInfo{Category::scene_visual, "scene_visual", kSceneVisualKinds,
                                  kSceneEmbeddingsSwitch, detail::kSceneEmbeddingsActive},
    EmbeddingCoverageCategoryInfo{Category::entity_primary_crop, "entity_primary_crop",
                                  kEntityPrimaryCropKinds, kEntityCropEmbeddingsSwitch,
                                  detail::kEntityPrimaryCropEmbeddingsActive},
    EmbeddingCoverageCategoryInfo{Category::speaker_voice, "speaker_voice", kSpeakerVoiceKinds,
                                  kVoiceEmbeddingsSwitch, detail::kSpeakerVoiceEmbeddingsActive},
};

}  // namespace

std::span<const EmbeddingCoverageCategoryInfo> embedding_coverage_categories() {
  return kCategories;
}

const EmbeddingCoverageCategoryInfo& embedding_coverage_category_info(
    EmbeddingCoverageCategory category) {
  for (const EmbeddingCoverageCategoryInfo& info : kCategories) {
    if (info.category == category) {
      return info;
    }
  }
  throw std::logic_error("unknown embedding coverage category");
}

EmbeddingCoverageCategory embedding_coverage_category_of(EmbeddingInputKind kind) {
  for (const EmbeddingCoverageCategoryInfo& info : kCategories) {
    for (const EmbeddingInputKind covered : info.input_kinds) {
      if (covered == kind) {
        return info.category;
      }
    }
  }
  throw std::logic_error("embedding input kind has no coverage category");
}

std::optional<EmbeddingCoverageCategory> parse_embedding_coverage_category(std::string_view key) {
  for (const EmbeddingCoverageCategoryInfo& info : kCategories) {
    if (info.key == key) {
      return info.category;
    }
  }
  return std::nullopt;
}

}  // namespace svp::package
