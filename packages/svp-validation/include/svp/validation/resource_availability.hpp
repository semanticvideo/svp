#pragma once

#include "svp/validation/report.hpp"

namespace svp::validation {

// True when the validator could not load its own registries or schemas, so the
// report says nothing about the package. A package that cannot be read because
// of its own bytes is unreadable without this being true.
[[nodiscard]] bool validation_resources_unavailable(const ValidationReport& report) noexcept;

}  // namespace svp::validation
