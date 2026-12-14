#pragma once

// Which build capability switch (svp/builder/capability_switches.hpp) omits
// each embedding coverage category, and whether a build's switches enable
// it. The categories and their switches are the shared table in
// svp/package/embedding_coverage_category.hpp.

#include "svp/builder/capability_switches.hpp"
#include "svp/package/embedding_coverage_category.hpp"

#include <optional>

namespace svp::builder {

// The capability switch that may omit the category; nullopt when it has none.
// Throws std::logic_error when the table names a switch the builder lacks.
[[nodiscard]] std::optional<CapabilitySwitchField> embedding_coverage_switch(
    svp::package::EmbeddingCoverageCategory category);

// False only when the category's switch is off.
[[nodiscard]] bool embedding_coverage_category_enabled(
    svp::package::EmbeddingCoverageCategory category, const CapabilitySwitches& switches);

}  // namespace svp::builder
