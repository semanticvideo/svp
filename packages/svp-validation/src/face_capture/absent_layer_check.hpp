#pragma once

#include "face_capture/face_check.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace svp::validation::face_capture {

// The package's files in the snapshot folder.
[[nodiscard]] std::vector<std::string> snapshot_files(const svp::package::PackageLayout& layout);

// Reports every part of the face layer in a package whose record says there
// is none, or that has no record (RC2 §23.7 rule 2). `reason` completes the
// sentence "the package has a face file although ...".
void check_layer_absent(const FaceCheck& check, std::string_view reason);

}  // namespace svp::validation::face_capture
