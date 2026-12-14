#pragma once

// Whether one coverage category's produced vectors cover its required
// sources exactly (RC2 §16.2.3): one vector per required source, none for
// anything else. A producer that could not run (missing model or runtime,
// failed decode or inference) leaves sources without vectors, and that gap
// is a build failure, never an empty category (§16.2.3 rule 2). An empty
// source set with no vectors is covered.

#include "svp/package/embedding_coverage_category.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>

namespace svp::builder {

struct EmbeddingCoverageGap {
  svp::package::EmbeddingCoverageCategory category = svp::package::EmbeddingCoverageCategory::visible_text;
  std::size_t required_count = 0;
  // Required sources without a vector; the first in source order.
  std::size_t missing_count = 0;
  std::string first_missing;
  // Vectors for a source that is not required, or a second vector for one
  // that is; the first in produced order.
  std::size_t unexpected_count = 0;
  std::string first_unexpected;

  bool operator==(const EmbeddingCoverageGap&) const = default;
};

// nullopt when `produced` (the source IDs of the category's produced rows)
// holds each of `required` exactly once and nothing else.
[[nodiscard]] std::optional<EmbeddingCoverageGap> find_embedding_coverage_gap(
    svp::package::EmbeddingCoverageCategory category, std::span<const std::string> required,
    std::span<const std::string> produced);

// A category whose produced vectors do not cover its required sources.
// `gap` holds the counts; `producer_blocker` is why the producer said it left
// sources out, when it said so.
class EmbeddingCoverageError : public std::runtime_error {
 public:
  EmbeddingCoverageError(EmbeddingCoverageGap gap, std::string producer_blocker);
  [[nodiscard]] const EmbeddingCoverageGap& gap() const noexcept { return gap_; }
  [[nodiscard]] const std::string& producer_blocker() const noexcept { return blocker_; }

 private:
  EmbeddingCoverageGap gap_;
  std::string blocker_;
};

}  // namespace svp::builder
