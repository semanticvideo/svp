#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// scene_text and scene_visual validation (RC2 §16.2.6): one scene_visual
// embedding per scene, one scene_transcript_window embedding per scene whose
// transcript window has words with observed text; a row's interval equals its
// scene's.

#include "embedding_category_validation.hpp"

namespace svp::validation {

[[nodiscard]] EmbeddingCategoryValidation scene_text_embedding_validation();
[[nodiscard]] EmbeddingCategoryValidation scene_visual_embedding_validation();

}  // namespace svp::validation
