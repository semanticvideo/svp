#pragma once

// The fixed list of embedding category validation units, one per coverage
// category, in RC2 §16.2.3 order. It already names every category, so a
// category's checks change only its own unit file.

#include "embedding_category_validation.hpp"

#include <span>

namespace svp::validation {

[[nodiscard]] std::span<const EmbeddingCategoryValidation> embedding_category_validations();

[[nodiscard]] const EmbeddingCategoryValidation& embedding_category_validation(
    svp::package::EmbeddingCoverageCategory category);

}  // namespace svp::validation
