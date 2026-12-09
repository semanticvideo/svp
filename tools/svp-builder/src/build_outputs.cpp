#include "svp/builder/build_outputs.hpp"

#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/video_build_parameters.hpp"

#include <set>
#include <system_error>

namespace svp::builder {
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
    std::error_code error;
    const auto resolved = std::filesystem::canonical(path, error);
    if (!error) {
      written_paths.insert(resolved);
    }
  }
  std::vector<BuildOutput> outputs;
  for (const BuildOutputCandidate& candidate : candidates) {
    std::error_code error;
    const auto path = std::filesystem::canonical(candidate.path, error);
    if (error || !written_paths.erase(path) || !std::filesystem::is_regular_file(path, error)) {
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
