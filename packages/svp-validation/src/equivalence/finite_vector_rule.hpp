#pragma once

#include "equivalence/equivalence_ledger.hpp"

#include <optional>
#include <span>

namespace svp::validation::equivalence {

// The finding for a pair of embedding vectors when either holds a NaN or
// infinite value: such a pair has no cosine similarity, so it is never
// equivalent (RC2 Section 5.16.2), even when both hold the same bits. The
// caller names the entry, layer and location. nullopt when both are finite.
[[nodiscard]] std::optional<EquivalenceFinding> non_finite_vector_finding(
    std::span<const float> left, std::span<const float> right);

}  // namespace svp::validation::equivalence
