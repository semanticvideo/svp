#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// shot_keyframe validation (RC2 §16.2.2, §16.2.3): one declared keyframe
// embedding per shot, in any set; a row uses its shot's designated start
// frame, sampled at that frame's time.

#include "embedding_category_validation.hpp"

namespace svp::validation {

[[nodiscard]] EmbeddingCategoryValidation shot_keyframe_embedding_validation();

}  // namespace svp::validation
