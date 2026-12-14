#pragma once

// The required embedding coverage categories of RC2 §16.2.3, in that order,
// with their coverage-record keys and request switches (§16.2.4).

#include <array>
#include <optional>
#include <string_view>

namespace svp::validation {

enum class EmbeddingCoverageCategory {
  transcript_chunk,
  visible_text,
  shot_keyframe,
  scene_text,
  scene_visual,
  entity_primary_crop,
  speaker_voice,
};

inline constexpr std::array kEmbeddingCoverageCategories{
    EmbeddingCoverageCategory::transcript_chunk,
    EmbeddingCoverageCategory::visible_text,
    EmbeddingCoverageCategory::shot_keyframe,
    EmbeddingCoverageCategory::scene_text,
    EmbeddingCoverageCategory::scene_visual,
    EmbeddingCoverageCategory::entity_primary_crop,
    EmbeddingCoverageCategory::speaker_voice,
};

[[nodiscard]] constexpr std::size_t category_index(EmbeddingCoverageCategory category) noexcept {
  return static_cast<std::size_t>(category);
}

// The key in provenance/embedding_coverage.json "categories".
[[nodiscard]] std::string_view embedding_coverage_category_key(EmbeddingCoverageCategory category);

[[nodiscard]] std::optional<EmbeddingCoverageCategory> parse_embedding_coverage_category(
    std::string_view key);

// The build switch that may omit the category by request; empty for
// visible_text and shot_keyframe, which have no switch.
[[nodiscard]] std::string_view embedding_coverage_category_switch(
    EmbeddingCoverageCategory category);

}  // namespace svp::validation
