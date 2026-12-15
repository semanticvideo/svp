#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// entity_primary_crop validation (RC2 §16.2.7): a row's frame and source
// evidence resolve to their layers. It enumerates no expected sources yet:
// that lands with the producer, with the replay of the winning evidence and
// its bounds.

#include "embedding_category_validation.hpp"

namespace svp::validation {

[[nodiscard]] EmbeddingCategoryValidation entity_crop_embedding_validation();

}  // namespace svp::validation
