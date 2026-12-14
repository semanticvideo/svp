#include "embedding_coverage_category.hpp"

namespace svp::validation {

std::string_view embedding_coverage_category_key(EmbeddingCoverageCategory category) {
  switch (category) {
    case EmbeddingCoverageCategory::transcript_chunk: return "transcript_chunk";
    case EmbeddingCoverageCategory::visible_text: return "visible_text";
    case EmbeddingCoverageCategory::shot_keyframe: return "shot_keyframe";
    case EmbeddingCoverageCategory::scene_text: return "scene_text";
    case EmbeddingCoverageCategory::scene_visual: return "scene_visual";
    case EmbeddingCoverageCategory::entity_primary_crop: return "entity_primary_crop";
    case EmbeddingCoverageCategory::speaker_voice: return "speaker_voice";
  }
  return {};
}

std::optional<EmbeddingCoverageCategory> parse_embedding_coverage_category(std::string_view key) {
  for (const auto category : kEmbeddingCoverageCategories) {
    if (embedding_coverage_category_key(category) == key) {
      return category;
    }
  }
  return std::nullopt;
}

std::string_view embedding_coverage_category_switch(EmbeddingCoverageCategory category) {
  switch (category) {
    case EmbeddingCoverageCategory::transcript_chunk: return "--transcript-chunk-embeddings";
    case EmbeddingCoverageCategory::scene_text:
    case EmbeddingCoverageCategory::scene_visual: return "--scene-embeddings";
    case EmbeddingCoverageCategory::entity_primary_crop: return "--entity-crop-embeddings";
    case EmbeddingCoverageCategory::speaker_voice: return "--voice-embeddings";
    case EmbeddingCoverageCategory::visible_text:
    case EmbeddingCoverageCategory::shot_keyframe: return {};
  }
  return {};
}

}  // namespace svp::validation
