#pragma once

// The files a build leaves, for the run report's `outputs` list
// (build_run_report.hpp). The command names the files its build may leave
// and the role of each (candidates); a candidate is an output when the
// build wrote it (an artifact_written progress event named it) and it is a
// regular file when the build ends. A file that was already there and that
// this build did not write is never listed.

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

namespace svp::builder {

namespace batch {
enum class VideoOutputFormat;  // video_build_parameters.hpp
}

enum class BuildOutputRole {
  // The .svp package.
  package,
  // The SVPI sidecar.
  svpi,
  // The media with its SVPI embedded.
  embedded,
  // The --max-resolution resized media left beside the output.
  resized_media,
};

[[nodiscard]] std::string_view build_output_role_name(BuildOutputRole role) noexcept;

struct BuildOutputCandidate {
  std::filesystem::path path;
  BuildOutputRole role = BuildOutputRole::package;
};

struct BuildOutput {
  // Absolute and lexically normal.
  std::filesystem::path path;
  std::uint64_t bytes = 0;
  BuildOutputRole role = BuildOutputRole::package;
};

// What a build's --out names, by its output format: the .svp package (the
// path resolve_package_skeleton_output_paths gives it), the SVPI sidecar, or
// the media with its SVPI embedded.
[[nodiscard]] BuildOutputCandidate primary_build_output(batch::VideoOutputFormat format,
                                                        const std::filesystem::path& output_path);

// `candidates` that are in `written` (compared as absolute, lexically normal
// paths) and are regular files now, in candidate order, each once.
[[nodiscard]] std::vector<BuildOutput> collect_build_outputs(
    const std::vector<BuildOutputCandidate>& candidates,
    const std::vector<std::filesystem::path>& written);

}  // namespace svp::builder
