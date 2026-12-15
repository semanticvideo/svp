#include "validation_error_text.hpp"

#include <algorithm>
#include <cstddef>

namespace svp::builder {
namespace {

// Enough to name every distinct problem of a typical refusal while the
// message stays readable on a terminal and in a job result.
constexpr std::size_t kReportedValidationErrors = 10;

}  // namespace

std::string validation_errors_text(
    const std::vector<svp::validation::ValidationFinding>& errors) {
  std::string text;
  const std::size_t reported = std::min(errors.size(), kReportedValidationErrors);
  for (std::size_t index = 0; index < reported; ++index) {
    const auto& finding = errors[index];
    text += "\n  " + finding.code + " " + finding.path + ": " + finding.message;
  }
  if (errors.size() > reported) {
    text += "\n  (" + std::to_string(errors.size() - reported) + " more)";
  }
  return text;
}

}  // namespace svp::builder
