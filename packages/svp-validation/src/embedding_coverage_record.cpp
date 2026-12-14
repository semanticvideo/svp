#include "embedding_coverage_record.hpp"

#include "json_record_fields.hpp"
#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"

#include <string>

namespace svp::validation {
namespace {

constexpr std::string_view kEnabledState = "enabled";
constexpr std::string_view kOmittedState = "omitted_by_request";

std::string category_path(EmbeddingCoverageCategory category) {
  return entry_report_path(kEmbeddingCoverageEntry) + "#/categories/" +
         std::string{embedding_coverage_category_key(category)};
}

}  // namespace

EmbeddingCoverageRecord read_embedding_coverage_record(ValidationReport& report,
                                                       const ValidationCodeRegistry& registry,
                                                       const std::filesystem::path& package_path,
                                                       const svp::package::PackageLayout& layout,
                                                       const nlohmann::json& schema) {
  EmbeddingCoverageRecord record;
  record.present = layout.has_entry(std::string{kEmbeddingCoverageEntry});
  if (!record.present) {
    return record;
  }

  const auto invalid = [&](std::string path, std::string message) {
    add_finding(report, make_finding(registry, kCodeEmbeddingRecordInvalid, std::move(path),
                                     std::move(message)));
  };

  const auto result =
      read_json_from_package(package_path, std::string{kEmbeddingCoverageEntry});
  if (!result.has_value()) {
    invalid(entry_report_path(kEmbeddingCoverageEntry),
            "The embedding coverage record is not readable JSON: " + result.error_message);
    return record;
  }
  bool valid = true;
  for (const auto& issue : validate_json_schema_subset(result.value, schema)) {
    invalid(entry_report_path(kEmbeddingCoverageEntry),
            "The embedding coverage record violates embedding-coverage.schema.json at " +
                issue.path + ": " + issue.message);
    valid = false;
  }

  std::array<EmbeddingCategoryState, kEmbeddingCoverageCategories.size()> states{};
  const auto categories =
      result.value.is_object() ? result.value.find("categories") : result.value.end();
  if (result.value.is_object() && categories != result.value.end() && categories->is_object()) {
    for (const auto category : kEmbeddingCoverageCategories) {
      const auto entry = categories->find(std::string{embedding_coverage_category_key(category)});
      if (entry == categories->end()) {
        continue;
      }
      const auto state = json_string_field(*entry, "state");
      const bool has_switch = json_has_field(*entry, "switch");
      if (state == kEnabledState) {
        states[category_index(category)] = EmbeddingCategoryState::enabled;
      } else if (state == kOmittedState) {
        states[category_index(category)] = EmbeddingCategoryState::omitted_by_request;
      }
      const bool omitted = state == kOmittedState;
      if (omitted != has_switch ||
          (has_switch && json_string_field(*entry, "switch") !=
                             embedding_coverage_category_switch(category))) {
        invalid(category_path(category),
                "A coverage category names its switch exactly when it is omitted_by_request, "
                "and the switch must be the category's own.");
        valid = false;
      }
    }
  }
  if (states[category_index(EmbeddingCoverageCategory::scene_text)] !=
      states[category_index(EmbeddingCoverageCategory::scene_visual)]) {
    invalid(category_path(EmbeddingCoverageCategory::scene_visual),
            "scene_text and scene_visual must share one state.");
    valid = false;
  }

  record.valid = valid;
  if (valid) {
    record.states = states;
  }
  return record;
}

}  // namespace svp::validation
