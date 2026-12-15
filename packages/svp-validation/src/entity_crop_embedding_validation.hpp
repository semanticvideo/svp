#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// entity_primary_crop validation (RC2 §16.2.7, §23.6 rules 4 and 5): one
// expected crop per retained entity; each row's frame and source evidence
// resolve to their layers; and each row's winner, bounds, sampling policy and
// sample time replay from the packaged evidence through the shared entity
// primary crop policy.

#include "embedding_category_validation.hpp"

namespace svp::validation {

[[nodiscard]] EmbeddingCategoryValidation entity_crop_embedding_validation();

}  // namespace svp::validation
