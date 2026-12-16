#pragma once

// A stand-in ffmpeg for builds that must fail at the first decoded frame: it
// says it decodes the audio of write_minimal_probe_json()'s source, and
// exits 0 for every command without decoding anything.

#include <filesystem>
#include <fstream>

namespace svp::builder::test {

inline std::filesystem::path write_no_frames_ffmpeg(const std::filesystem::path& dir) {
  const std::filesystem::path path = dir / "no-frames-ffmpeg";
  std::ofstream(path) << "#!/bin/sh\n"
                         "echo 'ffmpeg version test'\n"
                         "case \"$*\" in *-codecs*)\n"
                         "  echo ' -------'\n"
                         "  echo ' DEA.L. aac                  AAC';;\n"
                         "esac\n";
  std::filesystem::permissions(path, std::filesystem::perms::owner_all);
  return path;
}

}  // namespace svp::builder::test
