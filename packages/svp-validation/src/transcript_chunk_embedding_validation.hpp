#pragma once

// Owned by Wave 2 area A (transcript chunks).
//
// transcript_chunk validation (RC2 §16.2.5): one expected source per window
// of the transcript chunk policy, recomputed from the completed word stream;
// chunk records that differ from the policy's windows; a row's interval
// equals its chunk's. transcript/chunks.jsonl exists only for this category.

#include "embedding_category_validation.hpp"

namespace svp::validation {

[[nodiscard]] EmbeddingCategoryValidation transcript_chunk_embedding_validation();

}  // namespace svp::validation
