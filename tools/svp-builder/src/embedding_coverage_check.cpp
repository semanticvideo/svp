#include "embedding_coverage_check.hpp"

#include <map>
#include <utility>

namespace svp::builder {

using svp::package::EmbeddingCoverageCategory;
namespace {

std::string describe(const EmbeddingCoverageGap& gap, const std::string& blocker) {
  std::string message = "required " +
                        std::string(svp::package::embedding_coverage_category_info(gap.category).key) +
                        " embeddings are incomplete: " + std::to_string(gap.missing_count) +
                        " of " + std::to_string(gap.required_count) +
                        " required sources have no vector";
  if (gap.missing_count > 0) {
    message += " (first: " + gap.first_missing + ")";
  }
  if (gap.unexpected_count > 0) {
    message += ", and " + std::to_string(gap.unexpected_count) +
               " vectors are not for a required source or repeat one (first: " +
               gap.first_unexpected + ")";
  }
  if (!blocker.empty()) {
    message += "; producer: " + blocker;
  }
  return message;
}

}  // namespace

std::optional<EmbeddingCoverageGap> find_embedding_coverage_gap(
    EmbeddingCoverageCategory category, std::span<const std::string> required,
    std::span<const std::string> produced) {
  // How many vectors each required source may still take.
  std::map<std::string_view, std::size_t> open;
  for (const std::string& source : required) {
    ++open[source];
  }
  EmbeddingCoverageGap gap{.category = category, .required_count = required.size()};
  for (const std::string& source : produced) {
    const auto found = open.find(source);
    if (found != open.end() && found->second > 0) {
      --found->second;
      continue;
    }
    if (gap.unexpected_count++ == 0) {
      gap.first_unexpected = source;
    }
  }
  for (const std::string& source : required) {
    std::size_t& remaining = open.at(source);
    if (remaining == 0) {
      continue;
    }
    --remaining;
    if (gap.missing_count++ == 0) {
      gap.first_missing = source;
    }
  }
  if (gap.missing_count == 0 && gap.unexpected_count == 0) {
    return std::nullopt;
  }
  return gap;
}

EmbeddingCoverageError::EmbeddingCoverageError(EmbeddingCoverageGap gap,
                                               std::string producer_blocker)
    : std::runtime_error(describe(gap, producer_blocker)),
      gap_(std::move(gap)),
      blocker_(std::move(producer_blocker)) {}

}  // namespace svp::builder
