#pragma once

// Owned by Wave 2 area E (#223 speaker voice).
//
// Whether this version builds speaker_voice embeddings (RC2 §16.2.4 rule 6). The
// shared category table (embedding_coverage_category.cpp) reads this flag, so
// the builder's coverage record and the validator's enforcement both follow
// it. Set it to true in the change that lands the category's producer.

namespace svp::package::detail {

inline constexpr bool kSpeakerVoiceEmbeddingsActive = false;

}  // namespace svp::package::detail
