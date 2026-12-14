#pragma once

// The required embedding coverage categories (RC2 §16.2.3), in that order,
// with the input kinds whose rows cover each and the capability switch
// (svp/builder/capability_switches.hpp) that may omit it by request
// (§16.2.4). visible_text and shot_keyframe have no switch and are always
// enabled.

#include "svp/builder/capability_switches.hpp"
#include "svp/package/embedding_input_kind.hpp"

#include <optional>
#include <span>
#include <string_view>

namespace svp::builder {

enum class EmbeddingCoverageCategory {
  transcript_chunk,
  visible_text,
  shot_keyframe,
  scene_text,
  scene_visual,
  entity_primary_crop,
  speaker_voice,
};

// Every category, in RC2 §16.2.3 order.
[[nodiscard]] std::span<const EmbeddingCoverageCategory> embedding_coverage_categories();

// The coverage record's category name, for example "visible_text".
[[nodiscard]] std::string_view embedding_coverage_category_name(
    EmbeddingCoverageCategory category);

// The input kinds whose rows cover the category (RC2 §16.2.2).
[[nodiscard]] std::span<const svp::package::EmbeddingInputKind> embedding_coverage_input_kinds(
    EmbeddingCoverageCategory category);

// The category an input kind's rows cover.
[[nodiscard]] EmbeddingCoverageCategory embedding_coverage_category_of(
    svp::package::EmbeddingInputKind kind);

// The switch that may omit the category; nullopt when it has none.
[[nodiscard]] std::optional<CapabilitySwitchField> embedding_coverage_switch(
    EmbeddingCoverageCategory category);

// False only when the category's switch is off.
[[nodiscard]] bool embedding_coverage_category_enabled(EmbeddingCoverageCategory category,
                                                       const CapabilitySwitches& switches);

}  // namespace svp::builder
