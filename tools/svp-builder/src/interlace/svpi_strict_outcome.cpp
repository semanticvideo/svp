#include "svpi_strict_outcome.hpp"

#include "validation_error_text.hpp"

namespace svp::builder {

void require_strictly_valid_svpi(InterlaceCreateResult& result) {
  if (result.success && !result.validator_passed) {
    result.success = false;
    result.error_message = std::string(kSvpiFailedStrictValidation);
  }
  if (!result.success) {
    result.error_message += validation_errors_text(result.validation_errors);
  }
}

}  // namespace svp::builder
