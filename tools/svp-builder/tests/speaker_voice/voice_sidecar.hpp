#pragma once

// The same records as a sidecar, written by the sidecar writer, which leaves
// every WAV out.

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

// The sidecar validator's embedding and speaker voice findings about the
// .svpi. Requires that it reports no other error.
[[nodiscard]] std::vector<svp::validation::ValidationFinding> sidecar_voice_findings(
    const VoicePackageContents& contents, const std::string& name);

// The package validator's findings about that sidecar renamed to .svp, its
// sidecar mimetype unchanged.
[[nodiscard]] std::vector<svp::validation::ValidationFinding> posing_sidecar_voice_findings(
    const VoicePackageContents& contents, const std::string& name);

}  // namespace svp::builder::test
