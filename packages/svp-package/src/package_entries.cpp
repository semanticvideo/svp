#include "package_entries.hpp"

#include "svp/core/memory_diagnostics.hpp"
#include "svp/package/validation_report_storage.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>

namespace svp::package::detail {
namespace {

void add_ancestors(const std::string& entry_path, std::set<std::string>& dirs) {
  std::size_t slash = entry_path.find('/');
  while (slash != std::string::npos) {
    dirs.insert(entry_path.substr(0, slash + 1));
    slash = entry_path.find('/', slash + 1);
  }
}

}  // namespace

std::vector<ZipEntryOp> package_entries(const std::filesystem::path& staging_dir,
                                        const std::filesystem::path& source_path,
                                        const std::filesystem::path& excluded_directory,
                                        bool deterministic_ordering, PackageMeasure& timing) {
  std::set<std::string> dirs_to_add;
  std::map<std::string, std::filesystem::path> files_to_add;

  // Add required directories
  std::vector<std::string> required_dirs = {
    "media/",
    "transcript/",
    "timeline/",
    "entities/",
    "spatial/",
    "text/",
    "colors/",
    "relationships/",
    "embeddings/",
    "index/",
    "provenance/"
  };
  for (const auto& d : required_dirs) {
    dirs_to_add.insert(d);
  }

  // Walk staging directory
  if (std::filesystem::exists(staging_dir) && std::filesystem::is_directory(staging_dir)) {
    const auto excluded = excluded_directory.empty() ? std::filesystem::path{}
                                                      : std::filesystem::relative(excluded_directory, staging_dir);
    for (std::filesystem::recursive_directory_iterator it(staging_dir), end; it != end; ++it) {
      const auto& entry = *it;
      if (!excluded.empty() && entry.path().lexically_relative(staging_dir) == excluded) {
        it.disable_recursion_pending();
        continue;
      }
      std::filesystem::path rel_path = std::filesystem::relative(entry.path(), staging_dir);
      std::string rel_str = rel_path.string();
      // Normalize slashes
      std::replace(rel_str.begin(), rel_str.end(), '\\', '/');

      if (entry.is_directory()) {
        dirs_to_add.insert(rel_str + "/");
      } else if (entry.is_regular_file()) {
        files_to_add[rel_str] = entry.path();
        add_ancestors(rel_str, dirs_to_add);
      }
    }
  }

  // Add source media file
  if (!source_path.empty() && std::filesystem::exists(source_path)) {
    std::string ext = source_path.extension().string();
    std::string dest_path = "media/original/source_000" + ext;
    files_to_add[dest_path] = source_path;
    add_ancestors(dest_path, dirs_to_add);
  }
  svp::core::check_memory_limit("package.write.entries_gathered", {
      {"file_count", std::to_string(files_to_add.size())},
      {"dir_count", std::to_string(dirs_to_add.size())}
  });

  timing.mark("gather");

  // Create operations list
  std::vector<ZipEntryOp> ops;

  for (const auto& d : dirs_to_add) {
    ops.push_back(ZipEntryOp{d, true, {}});
  }
  for (const auto& pair : files_to_add) {
    ops.push_back(ZipEntryOp{pair.first, false, pair.second});
  }
  ops.push_back(ZipEntryOp{"manifest.json", false, {}, true});

  // Sort alphabetically for deterministic ordering
  if (deterministic_ordering) {
    std::sort(ops.begin(), ops.end(), [](const ZipEntryOp& a, const ZipEntryOp& b) {
      return a.name < b.name;
    });
  }

  timing.mark("order");

  return ops;
}

void prepare_report_update(zip_t* archive, std::vector<ZipEntryOp>& entries) {
  const auto report = std::find_if(entries.begin(), entries.end(), [](const auto& entry) {
    return entry.name == kValidationReportEntry && !entry.is_directory;
  });
  if (report == entries.end()) {
    throw std::runtime_error("missing staged validation report");
  }

  // The mimetype is always first and outside the sorted plan. Never trust
  // draft names as filesystem paths. All new sources come from staging.
  zip_uint64_t index = 0;
  const auto expect = [&](const std::string& name) {
    const char* original = zip_get_name(archive, index++, ZIP_FL_UNCHANGED);
    if (!original || name != original) {
      throw std::runtime_error("package draft no longer matches staging at " + name);
    }
  };
  expect("mimetype");
  for (auto it = entries.begin(); it != report; ++it) {
    expect(it->name);
  }

  // Appending alone would put validation.json last. libzip clones the prefix
  // up to the first deletion where supported, otherwise it streams it. It
  // recalculates all central directory offsets (including ZIP64) on close.
  const auto count = zip_get_num_entries(archive, ZIP_FL_UNCHANGED);
  if (count < 0) throw std::runtime_error("cannot list package draft");
  for (; index < static_cast<zip_uint64_t>(count); ++index) {
    if (zip_delete(archive, index) < 0) {
      throw std::runtime_error("cannot replace package draft suffix");
    }
  }
  entries.erase(entries.begin(), report);
}

}  // namespace svp::package::detail
