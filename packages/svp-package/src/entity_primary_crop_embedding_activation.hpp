#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// Whether this version builds entity_primary_crop embeddings (RC2 §16.2.4 rule 6). The
// shared category table (embedding_coverage_category.cpp) reads this flag, so
// the builder's coverage record and the validator's enforcement both follow
// it. True since the category's producer and validator landed.

namespace svp::package::detail {

inline constexpr bool kEntityPrimaryCropEmbeddingsActive = true;

}  // namespace svp::package::detail
