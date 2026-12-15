#pragma once

// interlace create's verdict on the SVPI it wrote. A build publishes only an
// SVPI that passed strict validation (RC2 section 20.5.1); one that was
// written but failed it is a failed build, and the recovery journal is kept,
// exactly as for an .svp package.

#include "svpi_strict_validation_message.hpp"

#include "svp/builder/interlace.hpp"

namespace svp::builder {

// Given a result whose `success` says the SVPI was written and whose
// `validator_passed` says it passed strict validation: an SVPI that was
// written but failed validation turns the result into a failure. A failure
// that carries validation errors, the SVPI's own or those of the package
// draft its sections come from, names them in its message.
void require_strictly_valid_svpi(InterlaceCreateResult& result);

}  // namespace svp::builder
