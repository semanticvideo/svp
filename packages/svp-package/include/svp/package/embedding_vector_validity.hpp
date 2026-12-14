#pragma once

// Acceptance check for one stored embedding vector (RC2 §5.10: normalized
// float32). The embedding block writer applies it to every vector it accepts,
// and the validator applies the same check to every vector it decodes, so a
// vector the builder writes is a vector the validator accepts.

#include <cstdint>
#include <span>
#include <string_view>

namespace svp::package {

// The float32 unit roundoff, 2^-24.
inline constexpr double kFloat32UnitRoundoff = 1.0 / 16777216.0;

// Largest accepted |L2 norm - 1| of a stored vector of a set with `dimension`
// declared dimensions: dimension x 2^-24 (RC2 §16.2.1 item 7, which owns the
// rule). A producer that L2-normalizes in float32 stays within about
// (dimension / 2 + 2) x 2^-24 of unit length, so this covers every
// conforming producer and still rejects a vector that was never normalized:
// 4.57763671875e-5 at 768 dimensions, 3.0517578125e-5 at 512.
[[nodiscard]] constexpr double embedding_unit_norm_tolerance(std::uint32_t dimension) noexcept {
  return static_cast<double>(dimension) * kFloat32UnitRoundoff;
}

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
  // The L2 norm differs from 1 by more than
  // embedding_unit_norm_tolerance(expected dimension).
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
