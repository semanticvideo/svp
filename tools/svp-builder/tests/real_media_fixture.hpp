#pragma once

// Decodable media for builds that run through the package stage: a short
// generated audio+video clip, and the ffmpeg and ffprobe ($SVP_FFMPEG /
// $SVP_FFPROBE or PATH) that wrote it and that the build decodes it with.
//
// A test binary runs its checks of decoded media only when given
// kRealMediaFlag, as a CTest entry of its own that skips on the "Skipping:"
// line write_real_media() prints: that line must be the run's first output.

#include "svp/vision/canonical_frame_input.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace svp::builder::test {

inline constexpr std::string_view kRealMediaFlag = "--real-media";

struct RealMedia {
  std::filesystem::path ffmpeg;
  std::filesystem::path ffprobe;
  std::filesystem::path clip;
};

// What write_real_media() makes the clip's video.
inline constexpr int kRealClipWidth = 320;
inline constexpr int kRealClipHeight = 180;
inline constexpr int kRealClipSeconds = 3;

// Writes the clip to `dir`. Empty, after saying why its checks are skipped,
// when ffmpeg or ffprobe is not installed.
inline std::optional<RealMedia> write_real_media(const std::filesystem::path& dir) {
  const char* ffmpeg = std::getenv("SVP_FFMPEG");
  const char* ffprobe = std::getenv("SVP_FFPROBE");
  RealMedia media{.ffmpeg = ffmpeg != nullptr ? ffmpeg : "ffmpeg",
                  .ffprobe = ffprobe != nullptr ? ffprobe : "ffprobe",
                  .clip = dir / "clip.mp4"};
  if (!svp::vision::ffmpeg_executable_available(media.ffmpeg) ||
      !svp::vision::ffmpeg_executable_available(media.ffprobe)) {
    std::cout << "Skipping: builds that decode video need ffmpeg and ffprobe "
                 "($SVP_FFMPEG / $SVP_FFPROBE or PATH)\n";
    return std::nullopt;
  }
  const std::string seconds = std::to_string(kRealClipSeconds);
  const std::string command =
      "\"" + media.ffmpeg.string() + "\" -nostdin -loglevel error -y"
      " -f lavfi -i testsrc2=size=" + std::to_string(kRealClipWidth) + "x" +
      std::to_string(kRealClipHeight) + ":rate=30:duration=" + seconds +
      " -f lavfi -i sine=frequency=440:sample_rate=48000:duration=" + seconds +
      " -c:v mjpeg -q:v 3 -c:a aac \"" + media.clip.string() + "\"";
  if (std::system(command.c_str()) != 0) {
    std::cerr << "could not write the test clip: " << command << "\n";
    std::abort();
  }
  return media;
}

}  // namespace svp::builder::test
