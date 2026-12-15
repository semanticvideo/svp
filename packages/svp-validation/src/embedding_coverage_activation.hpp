#pragma once

// Which required embedding coverage categories the validator enforces (RC2
// §16.2.4 rule 6, phased delivery).
//
// A category is enforced only once its reference producer exists. The shared
// category table (svp/package/embedding_coverage_category.hpp) marks a
// category active, from the category's own activation file, in the same
// change that lands its producer, so the builder records it and a default
// build validates strictly at every step. A category that needs an
// expected-source enumerator sets it in its validation unit
// (embedding_category_validations.hpp) in that same change.
//
// An inactive category is still honored when the coverage record declares it
// omitted by request: its output must then be absent, and the omission is
// reported as INFO_EMBEDDING_OMITTED_BY_REQUEST. Once every category is
// active, a category absent from a present coverage record is missing.

#include "svp/package/embedding_coverage_category.hpp"

#include <set>

namespace svp::validation {

struct EmbeddingCoverageActivation {
  std::set<svp::package::EmbeddingCoverageCategory> active_categories;

  [[nodiscard]] bool active(svp::package::EmbeddingCoverageCategory category) const {
    return active_categories.contains(category);
  }

  [[nodiscard]] bool all_active() const {
    return active_categories.size() == svp::package::embedding_coverage_categories().size();
  }
};

// The categories this version builds, as the shared category table marks them.
[[nodiscard]] inline EmbeddingCoverageActivation built_embedding_coverage_activation() {
  EmbeddingCoverageActivation activation;
  for (const auto& info : svp::package::embedding_coverage_categories()) {
    if (info.active) {
      activation.active_categories.insert(info.category);
    }
  }
  return activation;
}

}  // namespace svp::validation
