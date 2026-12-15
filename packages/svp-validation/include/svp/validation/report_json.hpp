#pragma once

#include "svp/validation/report.hpp"

#include <nlohmann/json.hpp>

namespace svp::validation {

void to_json(nlohmann::json& json, const ValidationFinding& finding);
// Reads what to_json wrote. Throws when a field is missing or the severity is
// unknown.
void from_json(const nlohmann::json& json, ValidationFinding& finding);
void to_json(nlohmann::json& json, const ValidationReport& report);

}  // namespace svp::validation

