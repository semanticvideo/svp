#include "embedding_coverage_record.hpp"

#include "json_record_fields.hpp"
#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"

#include <map>
#include <string>
#include <utility>

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;

constexpr std::string_view kEnabledState = "enabled";
constexpr std::string_view kOmittedState = "omitted_by_request";

std::string category_path(EmbeddingCoverageCategory category) {
  return entry_report_path(kEmbeddingCoverageEntry) + "#/categories/" +
         std::string{svp::package::embedding_coverage_category_info(category).key};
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

  // The listed states, kept only if the whole record is valid.
  EmbeddingCoverageRecord listed;
  const auto categories =
      result.value.is_object() ? result.value.find("categories") : result.value.end();
  if (result.value.is_object() && categories != result.value.end() && categories->is_object()) {
    for (const auto& info : svp::package::embedding_coverage_categories()) {
      const auto category = info.category;
      const auto entry = categories->find(std::string{info.key});
      if (entry == categories->end()) {
        continue;
      }
      const auto state = json_string_field(*entry, "state");
      const bool has_switch = json_has_field(*entry, "switch");
      if (state == kEnabledState) {
        listed.states[category] = EmbeddingCategoryState::enabled;
      } else if (state == kOmittedState) {
        listed.states[category] = EmbeddingCategoryState::omitted_by_request;
      }
      const bool omitted = state == kOmittedState;
      if (omitted != has_switch || (has_switch && (!info.omission_switch.has_value() ||
                                                   json_string_field(*entry, "switch") !=
                                                       info.omission_switch->flag))) {
        invalid(category_path(category),
                "A coverage category names its switch exactly when it is omitted_by_request, "
                "and the switch must be the category's own.");
        valid = false;
      }
    }
  }
  // Categories one switch omits together share one state (scene_text and
  // scene_visual under --scene-embeddings).
  std::map<std::string_view, EmbeddingCoverageCategory> first_of_switch;
  for (const auto& info : svp::package::embedding_coverage_categories()) {
    if (!info.omission_switch.has_value()) {
      continue;
    }
    const auto [first, inserted] =
        first_of_switch.emplace(info.omission_switch->flag, info.category);
    if (!inserted && listed.state(first->second) != listed.state(info.category)) {
      invalid(category_path(info.category),
              "Coverage categories omitted by one switch must share one state.");
      valid = false;
    }
  }

  record.valid = valid;
  if (valid) {
    record.states = std::move(listed.states);
  }
  return record;
}

}  // namespace svp::validation
