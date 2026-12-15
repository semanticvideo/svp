#include "svp/package/embedding_vector_validity.hpp"

#include <cmath>

namespace svp::package {

EmbeddingVectorCheck check_embedding_vector(std::span<const float> vector,
                                            std::uint32_t expected_dimension) {
  if (expected_dimension == 0 || vector.size() != expected_dimension) {
    return {.defect = EmbeddingVectorDefect::wrong_dimension};
  }
  double norm_squared = 0.0;
  for (const float component : vector) {
    if (!std::isfinite(component)) {
      return {.defect = EmbeddingVectorDefect::non_finite};
    }
    const double widened = component;
    norm_squared += widened * widened;
  }
  const double norm = std::sqrt(norm_squared);
  if (norm_squared == 0.0) {
    return {.defect = EmbeddingVectorDefect::zero_norm, .norm = norm};
  }
  if (std::abs(norm - 1.0) > embedding_unit_norm_tolerance(expected_dimension)) {
    return {.defect = EmbeddingVectorDefect::not_unit_norm, .norm = norm};
  }
  return {.defect = EmbeddingVectorDefect::none, .norm = norm};
}

std::string_view embedding_vector_defect_name(EmbeddingVectorDefect defect) {
  switch (defect) {
    case EmbeddingVectorDefect::none: return "none";
    case EmbeddingVectorDefect::wrong_dimension: return "wrong_dimension";
    case EmbeddingVectorDefect::non_finite: return "non_finite";
    case EmbeddingVectorDefect::zero_norm: return "zero_norm";
    case EmbeddingVectorDefect::not_unit_norm: return "not_unit_norm";
  }
  return "unknown";
}

}  // namespace svp::package
