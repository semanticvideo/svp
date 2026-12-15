#include "equivalence/finite_vector_rule.hpp"

#include "equivalence/payload_metrics.hpp"

#include <string>

namespace svp::validation::equivalence {

std::optional<EquivalenceFinding> non_finite_vector_finding(std::span<const float> left,
                                                            std::span<const float> right) {
  const bool left_finite = all_finite(left);
  const bool right_finite = all_finite(right);
  if (left_finite && right_finite) {
    return std::nullopt;
  }
  const std::string sides = left_finite    ? "the right vector"
                            : right_finite ? "the left vector"
                                           : "each vector";
  return EquivalenceFinding{
      .outcome = EquivalenceOutcome::not_equivalent,
      .rule = "embeddings.finite_vectors",
      .detail = sides + " holds a non-finite value, so it has no cosine similarity",
  };
}

}  // namespace svp::validation::equivalence
