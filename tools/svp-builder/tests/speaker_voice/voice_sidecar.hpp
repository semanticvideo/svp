#pragma once

// The same records as a sidecar, written by the sidecar writer, which leaves
// every WAV out. The sidecar validator does not read embeddings yet, so the
// speaker voice checks are run on the sidecar directly.

#include "speaker_voice/voice_package_contents.hpp"

#include "svp/validation/report.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace svp::builder::test {

// Writes the records of `contents` as a sidecar, which exists while `use`
// runs.
void with_voice_sidecar(const VoicePackageContents& contents, const std::string& name,
                        const std::function<void(const std::filesystem::path&)>& use);

// Requires the sidecar validator to accept the .svpi and returns the speaker
// voice checks' findings about it.
[[nodiscard]] std::vector<svp::validation::ValidationFinding> sidecar_voice_findings(
    const VoicePackageContents& contents, const std::string& name);

// The package validator's findings about that sidecar renamed to .svp, its
// sidecar mimetype unchanged.
[[nodiscard]] std::vector<svp::validation::ValidationFinding> posing_sidecar_voice_findings(
    const VoicePackageContents& contents, const std::string& name);

}  // namespace svp::builder::test
