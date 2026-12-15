#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// The embedding join unit for entity_primary_crop vectors, one per retained entity with eligible
// evidence (RC2 §16.2.7).
//
// Not implemented yet: its categories are inactive, so the join never calls
// it. It has no required-source enumerator, produces no vectors and applies
// no references.

#include "embedding_categories/embedding_category_producer.hpp"

namespace svp::builder {

[[nodiscard]] EmbeddingCategoryProducer entity_primary_crop_embedding_producer();

}  // namespace svp::builder
