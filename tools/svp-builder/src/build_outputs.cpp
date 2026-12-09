#include "svp/builder/build_outputs.hpp"

#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/video_build_parameters.hpp"

#include <algorithm>
#include <set>
#include <system_error>

namespace svp::builder {
namespace {

std::filesystem::path normal_absolute(const std::filesystem::path& path) {
  std::error_code ignored;
  const std::filesystem::path absolute = std::filesystem::absolute(path, ignored);
  return (absolute.empty() ? path : absolute).lexically_normal();
}

}  // namespace

std::string_view build_output_role_name(BuildOutputRole role) noexcept {
  switch (role) {
    case BuildOutputRole::package:
      return "package";
    case BuildOutputRole::svpi:
      return "svpi";
    case BuildOutputRole::embedded:
      return "embedded";
    case BuildOutputRole::resized_media:
      return "resized_media";
  }
  return "package";
}

BuildOutputCandidate primary_build_output(batch::VideoOutputFormat format,
                                          const std::filesystem::path& output_path) {
  switch (format) {
    case batch::VideoOutputFormat::svp:
      return {.path = resolve_package_skeleton_output_paths(output_path).package_path,
              .role = BuildOutputRole::package};
    case batch::VideoOutputFormat::svpi:
      return {.path = output_path, .role = BuildOutputRole::svpi};
    case batch::VideoOutputFormat::embedded_svpi:
      return {.path = output_path, .role = BuildOutputRole::embedded};
  }
  return {.path = output_path, .role = BuildOutputRole::package};
}

std::vector<BuildOutput> collect_build_outputs(const std::vector<BuildOutputCandidate>& candidates,
                                               const std::vector<std::filesystem::path>& written) {
  std::set<std::filesystem::path> written_paths;
  for (const std::filesystem::path& path : written) {
    written_paths.insert(normal_absolute(path));
  }
  std::vector<BuildOutput> outputs;
  for (const BuildOutputCandidate& candidate : candidates) {
    const std::filesystem::path path = normal_absolute(candidate.path);
    const bool listed = std::any_of(outputs.begin(), outputs.end(),
                                    [&path](const BuildOutput& output) { return output.path == path; });
    std::error_code error;
    if (listed || !written_paths.contains(path) ||
        !std::filesystem::is_regular_file(path, error)) {
      continue;
    }
    const std::uintmax_t bytes = std::filesystem::file_size(path, error);
    if (error) {
      continue;
    }
    outputs.push_back(BuildOutput{.path = path, .bytes = bytes, .role = candidate.role});
  }
  return outputs;
}

}  // namespace svp::builder
