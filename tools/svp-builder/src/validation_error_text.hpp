#pragma once

// The validation errors a refused artifact's failure message ends with. The
// refused file is never published, so its message is where a user, a batch
// report or another Mac's job result learns why.

#include "svp/validation/report.hpp"

#include <string>
#include <vector>

namespace svp::builder {

// One line per error finding, each after a line break: its code, path and
// message. Long lists end with how many more there are. Empty for no errors.
[[nodiscard]] std::string validation_errors_text(
    const std::vector<svp::validation::ValidationFinding>& errors);

}  // namespace svp::builder
