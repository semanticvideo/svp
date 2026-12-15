#include "speaker_voice/voice_package_checks.hpp"

#include "controlled_sherpa.hpp"
#include "speaker_voice/voice_scenarios.hpp"
#include "speaker_voice/voice_staging.hpp"

#include <algorithm>

namespace svp::builder::test {
namespace {

using svp::validation::ValidationFinding;
using svp::validation::test::require;

constexpr auto kDimension = static_cast<std::int32_t>(svp::audio::kVoiceEmbeddingDimension);

VoicePackageContents staged_package(void (*stage)(VoiceStaging&)) {
  svp::audio::test::ControlledSherpa sherpa(kDimension);
  VoiceStaging staging("validation");
  stage(staging);
  return voice_package(staging, staging.embed());
}

}  // namespace

const VoicePackageContents& diarized_package() {
  static const VoicePackageContents contents = staged_package(stage_diarized_voice);
  return contents;
}

const VoicePackageContents& microphone_package() {
  static const VoicePackageContents contents = staged_package(stage_microphone_voice);
  return contents;
}

std::string line(const std::string& path, int number) {
  return path + ":" + std::to_string(number);
}

void require_finding(const std::vector<ValidationFinding>& findings, const std::string& name,
                     std::string_view code, const std::string& path, std::string_view cause) {
  require(std::any_of(findings.begin(), findings.end(),
                      [&](const ValidationFinding& finding) {
                        return finding.code == code && finding.path == path &&
                               finding.message.find(cause) != std::string::npos;
                      }),
          name + " is " + std::string(code) + " at " + path + " (" + std::string(cause) +
              "):" + describe(findings));
}

void require_rejected(VoicePackageContents contents, const PackageEdit& edit,
                      const std::string& name, std::string_view code, const std::string& path,
                      std::string_view cause) {
  edit(contents);
  require_finding(voice_findings(contents, "voice-" + name), name, code, path, cause);
}

void require_accepted(VoicePackageContents contents, const PackageEdit& edit,
                      const std::string& name) {
  edit(contents);
  const auto findings = voice_findings(contents, "voice-" + name);
  require(findings.empty(), name + " has no findings:" + describe(findings));
}

}  // namespace svp::builder::test
