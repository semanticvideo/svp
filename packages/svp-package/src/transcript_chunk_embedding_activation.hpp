#pragma once

// Owned by Wave 2 area A (transcript chunks).
//
// Whether this version builds transcript_chunk embeddings (RC2 §16.2.4 rule 6). The
// shared category table (embedding_coverage_category.cpp) reads this flag, so
// the builder's coverage record and the validator's enforcement both follow
// it.

namespace svp::package::detail {

inline constexpr bool kTranscriptChunkEmbeddingsActive = true;

}  // namespace svp::package::detail
