#pragma once

// THE ACTIVATION POINT of required embedding coverage enforcement (RC2
// §16.2.4 rule 6, phased delivery).
//
// A category is enforced only once its reference producer exists. The change
// that lands a category's producer flips that category to true here, in the
// same commit, so a default build validates strictly at every step:
//
//   transcript_chunk     transcript chunk producer (#225 Wave 2 A)
//   scene_text           scene producer            (#225 Wave 2 B)
//   scene_visual         scene producer            (#225 Wave 2 B)
//   entity_primary_crop  entity crop producer      (#225 Wave 2 C), which also
//                        registers its expected-source enumerator
//   speaker_voice        voice producer            (#223 Wave 2 E), which also
//                        registers its expected-source enumerator
//
// An inactive category is still honored when the coverage record declares it
// omitted by request: its output must then be absent, and the omission is
// reported as INFO_EMBEDDING_OMITTED_BY_REQUEST. Once every category is
// active, a category absent from a present coverage record is missing.

#include "embedding_coverage_category.hpp"

namespace svp::validation {

struct EmbeddingCoverageActivation {
  bool transcript_chunk = false;

  bool visible_text = false;

  bool shot_keyframe = false;

  bool scene_text = false;

  bool scene_visual = false;

  bool entity_primary_crop = false;

  bool speaker_voice = false;

  [[nodiscard]] constexpr bool active(EmbeddingCoverageCategory category) const noexcept {
    switch (category) {
      case EmbeddingCoverageCategory::transcript_chunk: return transcript_chunk;
      case EmbeddingCoverageCategory::visible_text: return visible_text;
      case EmbeddingCoverageCategory::shot_keyframe: return shot_keyframe;
      case EmbeddingCoverageCategory::scene_text: return scene_text;
      case EmbeddingCoverageCategory::scene_visual: return scene_visual;
      case EmbeddingCoverageCategory::entity_primary_crop: return entity_primary_crop;
      case EmbeddingCoverageCategory::speaker_voice: return speaker_voice;
    }
    return false;
  }

  [[nodiscard]] constexpr bool all_active() const noexcept {
    return transcript_chunk && visible_text && shot_keyframe && scene_text && scene_visual &&
           entity_primary_crop && speaker_voice;
  }
};

inline constexpr EmbeddingCoverageActivation kEmbeddingCoverageActivation{
    .transcript_chunk = false,

    .visible_text = true,

    .shot_keyframe = true,

    .scene_text = false,

    .scene_visual = false,

    .entity_primary_crop = false,

    .speaker_voice = false,
};

}  // namespace svp::validation
