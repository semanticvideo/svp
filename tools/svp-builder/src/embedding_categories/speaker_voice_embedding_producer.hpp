#pragma once

// Owned by Wave 2 area E (#223 speaker voice).
//
// The embedding join unit for speaker_voice and speaker_voice_observation vectors (RC2 §16.2.8).
//
// Not implemented yet: its categories are inactive, so the join never calls
// it. It has no required-source enumerator, produces no vectors and applies
// no references.

#include "embedding_categories/embedding_category_producer.hpp"

namespace svp::builder {

[[nodiscard]] EmbeddingCategoryProducer speaker_voice_embedding_producer();

}  // namespace svp::builder
