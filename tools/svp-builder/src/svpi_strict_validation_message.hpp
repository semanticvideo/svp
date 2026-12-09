#pragma once

// The failure a build reports for an SVPI it wrote that failed strict
// validation (RC2 section 20.5.1), the same whether the package build or
// interlace create found it.

#include <string_view>

namespace svp::builder {

inline constexpr std::string_view kSvpiFailedStrictValidation =
    "the SVPI failed strict validation";

}  // namespace svp::builder
