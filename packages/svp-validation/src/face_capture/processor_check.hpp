#pragma once

#include "face_capture/face_check.hpp"

#include <string_view>

namespace svp::validation::face_capture {

// Checks the face capture processor record (RC2 §18.4 rule 4): that there is
// exactly one, that its status is `state`, and that it names its models,
// which provenance/model_hashes.jsonl must know, its runtime, decoder,
// picture encoder, inputs and outputs. Returns it, or nullptr when there is
// none.
[[nodiscard]] const JsonLineRecord* check_capture_processor(const FaceCheck& check,
                                                            std::string_view state);

}  // namespace svp::validation::face_capture
