#include "svpi_strict_outcome.hpp"

namespace svp::builder {

void require_strictly_valid_svpi(InterlaceCreateResult& result) {
  if (result.success && !result.validator_passed) {
    result.success = false;
    result.error_message = std::string(kSvpiFailedStrictValidation);
  }
}

}  // namespace svp::builder
