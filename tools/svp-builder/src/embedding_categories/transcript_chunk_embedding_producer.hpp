#pragma once

// Owned by Wave 2 area A (transcript chunks).
//
// The embedding join unit for transcript_chunk vectors, one per window of the transcript chunk policy
// (RC2 §16.2.5).
//
// Not implemented yet: its categories are inactive, so the join never calls
// it. It has no required-source enumerator, produces no vectors and applies
// no references.

#include "embedding_categories/embedding_category_producer.hpp"

namespace svp::builder {

[[nodiscard]] EmbeddingCategoryProducer transcript_chunk_embedding_producer();

}  // namespace svp::builder
