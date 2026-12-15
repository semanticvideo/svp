#pragma once

// Owned by Wave 2 area E (#223 speaker voice).
//
// speaker_voice validation (RC2 §16.2.8): the voice category of the shared
// record and coverage validators. It enumerates no expected sources and has
// no row or category checks yet; they land with the voice producer. The voice
// interval is the envelope of the selected samples, which the voice evidence
// check owns. transcript/speaker_voice_observations.jsonl exists only for
// this category.

#include "embedding_category_validation.hpp"

namespace svp::validation {

[[nodiscard]] EmbeddingCategoryValidation speaker_embedding_validation();

}  // namespace svp::validation
