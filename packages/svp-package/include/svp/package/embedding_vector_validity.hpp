#pragma once

// Acceptance check for one stored embedding vector (RC2 §5.10: normalized
// float32). The embedding block writer applies it to every vector it accepts,
// and the validator applies the same check to every vector it decodes, so a
// vector the builder writes is a vector the validator accepts.

#include <cstdint>
#include <span>
#include <string_view>

namespace svp::package {

// Largest accepted |L2 norm - 1| of a stored float32 vector. Producers
// L2-normalize in float32: the squared norm is accumulated in float32, whose
// relative rounding error grows to about dimension x 2^-24 in the worst case
// (4.9e-4 at 8192 dimensions, 4.6e-5 at the 768 of the reference text and
// vision sets, 3.1e-5 at the 512 of the voice set). The tolerance covers that
// roundoff for every dimension up to 8192 with headroom, while any vector that
// was not normalized at all (raw model outputs are far from unit length) is
// rejected.
inline constexpr double kEmbeddingUnitNormTolerance = 1e-3;

enum class EmbeddingVectorDefect {
  none,
  // The vector does not have the set's declared dimension.
  wrong_dimension,
  // A component is NaN or infinite.
  non_finite,
  // Every component is zero: the producer had nothing to normalize, so the
  // vector carries no direction. Reported apart from not_unit_norm because it
  // means the input was unembeddable, not that normalization was skipped.
  zero_norm,
  // The L2 norm differs from 1 by more than kEmbeddingUnitNormTolerance.
  not_unit_norm,
};

struct EmbeddingVectorCheck {
  EmbeddingVectorDefect defect = EmbeddingVectorDefect::none;
  // The L2 norm, accumulated in double precision in component order; 0 when
  // the dimension is wrong or a component is not finite.
  double norm = 0.0;
};

// Checks the dimension, then finiteness, then the norm. The squared norm is
// summed in double precision in component order, so the result does not
// depend on how a caller batches vectors.
[[nodiscard]] EmbeddingVectorCheck check_embedding_vector(
    std::span<const float> vector, std::uint32_t expected_dimension);

[[nodiscard]] std::string_view embedding_vector_defect_name(EmbeddingVectorDefect defect);

}  // namespace svp::package
