#include "svp/validation/resource_availability.hpp"

#include "svp/validation/code_registry.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace svp::validation {

bool validation_resources_unavailable(const ValidationReport& report) noexcept {
  constexpr std::array<std::string_view, 4> kResourceCodes{
      kTempCodeRegistryUnreadable,
      kTempCodeRegistryInvalid,
      kTempCodeSchemaUnreadable,
      kTempCodeSchemaInvalid,
  };
  return report.status == ValidationStatus::unreadable &&
         std::ranges::any_of(report.errors, [&](const ValidationFinding& finding) {
           return std::ranges::find(kResourceCodes, finding.code) != kResourceCodes.end();
         });
}

}  // namespace svp::validation
