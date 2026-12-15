#pragma once

// Owned by no Wave 2 area (frozen).
//
// visible_text validation (RC2 §16.2.3): one text embedding per visible-text
// observation with text, keyed by the observation's text region (the
// existing OCR reference); a row's interval equals its text region's.

#include "embedding_category_validation.hpp"

namespace svp::validation {

[[nodiscard]] EmbeddingCategoryValidation visible_text_embedding_validation();

}  // namespace svp::validation
