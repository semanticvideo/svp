#pragma once

#include "package_measure.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace svp::package::detail {

struct ZipEntryOp {
  std::string name;
  bool is_directory;
  std::filesystem::path source_path;
  bool is_manifest = false;
};

std::vector<ZipEntryOp> package_entries(const std::filesystem::path& staging_dir,
                                        const std::filesystem::path& source_path,
                                        const std::filesystem::path& excluded_directory,
                                        bool deterministic_ordering, PackageMeasure& timing);

// The draft and final plan differ only by the staged report. Keep the
// unchanged local records and replace the suffix in the final sorted order.
void prepare_report_update(zip_t* archive, std::vector<ZipEntryOp>& entries);

}  // namespace svp::package::detail
