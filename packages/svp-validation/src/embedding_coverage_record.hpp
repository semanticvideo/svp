#pragma once

// provenance/embedding_coverage.json (RC2 §16.2.4): which categories the
// build requested and which it omitted by request.

#include "svp/package/embedding_coverage_category.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <map>

namespace svp::validation {

inline constexpr std::string_view kEmbeddingCoverageEntry = "provenance/embedding_coverage.json";

enum class EmbeddingCategoryState {
  // Not listed, or the record is absent or invalid.
  absent,
  enabled,
  omitted_by_request,
};

struct EmbeddingCoverageRecord {
  // The entry exists. A package without it is a legacy package (RC2
  // §16.2.9): no omission is recorded and every category is expected.
  bool present = false;
  // The record passed its schema and cross-field rules. An invalid record
  // records no omission, so its categories read as absent.
  bool valid = false;
  // Categories the record lists as enabled or omitted_by_request.
  std::map<svp::package::EmbeddingCoverageCategory, EmbeddingCategoryState> states;

  [[nodiscard]] EmbeddingCategoryState state(
      svp::package::EmbeddingCoverageCategory category) const {
    const auto found = states.find(category);
    return found == states.end() ? EmbeddingCategoryState::absent : found->second;
  }
};

// Reads and checks the record against embedding-coverage.schema.json and the
// rules the schema cannot state: `switch` is present exactly when a category
// is omitted_by_request, and scene_text and scene_visual share one state.
// Violations are ERR_EMBEDDING_RECORD_INVALID.
[[nodiscard]] EmbeddingCoverageRecord read_embedding_coverage_record(
    ValidationReport& report,
    const ValidationCodeRegistry& registry,
    const std::filesystem::path& package_path,
    const svp::package::PackageLayout& layout,
    const nlohmann::json& schema);

}  // namespace svp::validation
