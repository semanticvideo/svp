#pragma once

// The required embedding coverage categories (RC2 §16.2.3), shared by the
// builder that writes provenance/embedding_coverage.json and the validator
// that checks it. For each category, in RC2 order: its coverage record key,
// the input kinds whose rows cover it (§16.2.2), the capability switch that
// may omit it by request (§16.2.4), and whether this version builds it.
//
// A category this version does not build yet is inactive: the coverage
// record leaves it out, never records it as omitted by request (§16.2.4
// rule 6). visible_text and shot_keyframe have no switch.

#include "svp/package/embedding_input_kind.hpp"

#include <optional>
#include <span>
#include <string_view>

namespace svp::package {

enum class EmbeddingCoverageCategory {
  transcript_chunk,
  visible_text,
  shot_keyframe,
  scene_text,
  scene_visual,
  entity_primary_crop,
  speaker_voice,
};

// A capability switch that may omit categories: its command-line option,
// which the coverage record names, and its build-settings name.
struct EmbeddingCoverageSwitch {
  std::string_view flag;
  std::string_view name;
};

inline constexpr EmbeddingCoverageSwitch kTranscriptChunkEmbeddingsSwitch{
    "--transcript-chunk-embeddings", "transcript_chunk_embeddings"};
inline constexpr EmbeddingCoverageSwitch kSceneEmbeddingsSwitch{"--scene-embeddings",
                                                                "scene_embeddings"};
inline constexpr EmbeddingCoverageSwitch kEntityCropEmbeddingsSwitch{
    "--entity-crop-embeddings", "entity_crop_embeddings"};
inline constexpr EmbeddingCoverageSwitch kVoiceEmbeddingsSwitch{"--voice-embeddings",
                                                                "voice_embeddings"};

struct EmbeddingCoverageCategoryInfo {
  EmbeddingCoverageCategory category;
  // The coverage record key, for example "visible_text".
  std::string_view key;
  std::span<const EmbeddingInputKind> input_kinds;
  // nullopt for a category no switch can omit.
  std::optional<EmbeddingCoverageSwitch> omission_switch;
  // This version builds the category (its producer has landed). A category
  // that a Wave 2 producer delivers reads this from its own activation file
  // under packages/svp-package/src (for example
  // transcript_chunk_embedding_activation.hpp).
  bool active = false;
};

// Every category, in RC2 §16.2.3 order.
[[nodiscard]] std::span<const EmbeddingCoverageCategoryInfo> embedding_coverage_categories();

[[nodiscard]] const EmbeddingCoverageCategoryInfo& embedding_coverage_category_info(
    EmbeddingCoverageCategory category);

// The category an input kind's rows cover.
[[nodiscard]] EmbeddingCoverageCategory embedding_coverage_category_of(EmbeddingInputKind kind);

// nullopt for a key that is not a coverage category.
[[nodiscard]] std::optional<EmbeddingCoverageCategory> parse_embedding_coverage_category(
    std::string_view key);

}  // namespace svp::package
