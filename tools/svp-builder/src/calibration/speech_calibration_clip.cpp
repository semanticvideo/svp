#include "calibration/speech_calibration_clip.hpp"

#include "svp/core/executable_path.hpp"

#include <stdexcept>
#include <string>
#include <system_error>

namespace svp::builder::calibration {

std::filesystem::path shipped_speech_calibration_clip(const std::filesystem::path& executable) {
  const std::filesystem::path clip =
      (executable.parent_path() / std::string(kSpeechCalibrationClipFromExecutableDir))
          .lexically_normal();
  std::error_code error;
  if (!std::filesystem::is_regular_file(clip, error)) {
    throw std::runtime_error(
        "the speech calibration clip that ships with svp-builder is missing: " + clip.string());
  }
  return clip;
}

std::filesystem::path copy_speech_calibration_clip(const std::filesystem::path& shipped_clip,
                                                   const std::filesystem::path& directory) {
  const std::filesystem::path clip = directory / shipped_clip.filename();
  std::error_code error;
  std::filesystem::create_directories(directory, error);
  if (!error) {
    std::filesystem::copy_file(shipped_clip, clip,
                               std::filesystem::copy_options::overwrite_existing, error);
  }
  if (error) {
    throw std::runtime_error("cannot copy the speech calibration clip " + shipped_clip.string() +
                             " to " + clip.string() + ": " + error.message());
  }
  return clip;
}

std::filesystem::path write_speech_calibration_clip(const std::filesystem::path& /*ffmpeg*/,
                                                    const std::filesystem::path& directory) {
  return copy_speech_calibration_clip(
      shipped_speech_calibration_clip(svp::core::resolve_current_executable()), directory);
}

}  // namespace svp::builder::calibration
