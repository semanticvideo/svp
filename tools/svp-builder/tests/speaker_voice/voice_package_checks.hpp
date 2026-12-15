#pragma once

// What the validator tests start from and how they state their expectation:
// the producer's real output in each diarization mode, changed by one edit.

#include "speaker_voice/voice_package_contents.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder::test {

using PackageEdit = std::function<void(VoicePackageContents&)>;

[[nodiscard]] const VoicePackageContents& diarized_package();
[[nodiscard]] const VoicePackageContents& microphone_package();

// The report path of one record.
[[nodiscard]] std::string line(const std::string& path, int number);

// `findings` has one of `code` at `path` whose message contains `cause`.
void require_finding(const std::vector<svp::validation::ValidationFinding>& findings,
                     const std::string& name, std::string_view code, const std::string& path,
                     std::string_view cause);
// `edit` applied to `contents` is reported as `code` at `path`, for `cause`.
void require_rejected(VoicePackageContents contents, const PackageEdit& edit,
                      const std::string& name, std::string_view code, const std::string& path,
                      std::string_view cause = {});
// `edit` applied to `contents` adds no finding about speaker voice.
void require_accepted(VoicePackageContents contents, const PackageEdit& edit,
                      const std::string& name);

}  // namespace svp::builder::test
