#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// The embedding join unit for scene_transcript_window and scene_visual vectors (RC2 §16.2.6).
//
// Not implemented yet: its categories are inactive, so the join never calls
// it. It has no required-source enumerator, produces no vectors and applies
// no references.

#include "embedding_categories/embedding_category_producer.hpp"

namespace svp::builder {

[[nodiscard]] EmbeddingCategoryProducer scene_embedding_producer();

}  // namespace svp::builder
