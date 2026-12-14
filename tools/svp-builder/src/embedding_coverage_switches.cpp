#include "embedding_coverage_switches.hpp"

#include <stdexcept>
#include <string>

namespace svp::builder {

std::optional<CapabilitySwitchField> embedding_coverage_switch(
    svp::package::EmbeddingCoverageCategory category) {
  const svp::package::EmbeddingCoverageCategoryInfo& info =
      svp::package::embedding_coverage_category_info(category);
  if (!info.omission_switch.has_value()) {
    return std::nullopt;
  }
  for (const CapabilitySwitchField& field : capability_switch_fields()) {
    if (field.name == info.omission_switch->name) {
      return field;
    }
  }
  throw std::logic_error("embedding coverage category " + std::string(info.key) +
                         " names a switch the builder does not have");
}

bool embedding_coverage_category_enabled(svp::package::EmbeddingCoverageCategory category,
                                         const CapabilitySwitches& switches) {
  const std::optional<CapabilitySwitchField> field = embedding_coverage_switch(category);
  return !field.has_value() || switches.*field->member;
}

}  // namespace svp::builder
