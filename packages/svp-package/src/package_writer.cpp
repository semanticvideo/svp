#include "svp/package/package_writer.hpp"
#include "package_entries.hpp"

#include "svp/core/memory_diagnostics.hpp"
#include "svp/package/output_directory.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <zip.h>

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace svp::package {
namespace {

std::string zip_error_message(int error_code) {
  zip_error_t error;
  zip_error_init_with_code(&error, error_code);
  std::string message = zip_error_strerror(&error);
  zip_error_fini(&error);
  return message;
}

bool starts_with(std::string_view str, std::string_view prefix) {
  return str.size() >= prefix.size() && str.compare(0, prefix.size(), prefix) == 0;
}

bool ends_with(std::string_view str, std::string_view suffix) {
  return str.size() >= suffix.size() && str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool should_store_uncompressed(std::string_view name) {
  if (name == "mimetype") {
    return true;
  }
  if (name == "index/index.sqlite") {
    return true;
  }
  if (starts_with(name, "spatial/") && (ends_with(name, ".svpdz") || ends_with(name, ".svpmz"))) {
    return true;
  }
  if (starts_with(name, "embeddings/") && ends_with(name, ".svpez")) {
    return true;
  }
  // JPEGs do not compress further.
  if (starts_with(name, svp::vision::face_capture::kFaceSnapshotFolder)) {
    return true;
  }
  if (starts_with(name, "media/original/")) {
    return true;
  }
  return false;
}

}  // namespace

bool write_package_skeleton(
    const std::filesystem::path& package_path,
    const std::filesystem::path& staging_dir,
    const std::filesystem::path& source_path,
    const nlohmann::json& manifest_json,
    const PackageWriterOptions& options) {
  try {
    PackageMeasure timing(options.measure_stage, package_path);
    ensure_parent_directory(package_path);
    const bool updating = !options.validated_draft.empty();
    const std::filesystem::path temp_path = updating ? options.validated_draft
                                                     : std::filesystem::path(package_path.string() + ".tmp");
    if (updating && (!options.deterministic_ordering || temp_path == package_path)) {
      throw std::invalid_argument("expected a private, sorted package draft");
    }
    svp::core::check_memory_limit("package.write.begin", {
        {"package_path", package_path.string()},
        {"staging_dir", staging_dir.string()},
        {"source_path", source_path.string()}
    });

    // 1. Prepare contents that need to be kept alive for the buffer sources
    std::string mimetype_content = "application/vnd.svp+zip";
    std::string manifest_content = manifest_json.dump(2) + "\n";

    // 2. Open ZIP
    int error_code = ZIP_ER_OK;
    zip_t* archive = zip_open(temp_path.c_str(), updating ? 0 : ZIP_CREATE | ZIP_TRUNCATE, &error_code);
    if (!archive) {
      throw std::runtime_error("failed to open zip file for writing: " + zip_error_message(error_code));
    }

    // Use a custom deleter to ensure clean discard/close and atomic cleanup
    struct ZipGuard {
      zip_t* archive;
      std::filesystem::path temp_path;
      bool keep_file;
      ~ZipGuard() {
        if (archive) {
          zip_discard(archive);
        }
        if (!keep_file) {
          std::error_code ignored;
          std::filesystem::remove(temp_path, ignored);
        }
      }
    } guard{archive, temp_path, updating};

    if (!updating) {
      // 3. Add mimetype first
      zip_source_t* mime_source = zip_source_buffer(archive, mimetype_content.data(), mimetype_content.size(), 0);
      if (!mime_source) {
        throw std::runtime_error("failed to create zip source for mimetype");
      }
      zip_int64_t mime_index = zip_file_add(archive, "mimetype", mime_source, ZIP_FL_OVERWRITE);
      if (mime_index < 0) {
        zip_source_free(mime_source);
        throw std::runtime_error("failed to add mimetype to zip");
      }
      if (zip_set_file_compression(archive, mime_index, ZIP_CM_STORE, 0) < 0) {
        throw std::runtime_error("failed to set compression for mimetype");
      }
    }
    timing.mark(updating ? "open_draft" : "open_and_mimetype");

    auto ops = detail::package_entries(staging_dir, source_path, options.staging_excluded_directory,
                                       options.deterministic_ordering, timing);
    if (updating) {
      detail::prepare_report_update(archive, ops);
      timing.mark("prepare_suffix");
    }

    // 5. Add all sorted entries
    for (const auto& op : ops) {
      if (op.is_directory) {
        if (zip_dir_add(archive, op.name.c_str(), 0) < 0) {
          throw std::runtime_error("failed to add directory " + op.name);
        }
      } else if (op.is_manifest) {
        svp::core::check_memory_limit("package.write.add_manifest", {
            {"entry", op.name},
            {"bytes", std::to_string(manifest_content.size())}
        });
        zip_source_t* manifest_source = zip_source_buffer(archive, manifest_content.data(), manifest_content.size(), 0);
        if (!manifest_source) {
          throw std::runtime_error("failed to create zip source for manifest.json");
        }
        zip_int64_t idx = zip_file_add(archive, "manifest.json", manifest_source, ZIP_FL_OVERWRITE);
        if (idx < 0) {
          zip_source_free(manifest_source);
          throw std::runtime_error("failed to add manifest.json to zip");
        }
      } else {
        const std::uintmax_t file_size =
            std::filesystem::exists(op.source_path)
                ? std::filesystem::file_size(op.source_path)
                : 0;
        svp::core::check_memory_limit("package.write.add_file.begin", {
            {"entry", op.name},
            {"source_path", op.source_path.string()},
            {"bytes", std::to_string(file_size)},
            {"store", should_store_uncompressed(op.name) ? "true" : "false"}
        });
        zip_source_t* file_source = zip_source_file(archive, op.source_path.string().c_str(), 0, 0);
        if (!file_source) {
          throw std::runtime_error("failed to create zip source for staged file: " + op.source_path.string());
        }
        zip_int64_t idx = zip_file_add(archive, op.name.c_str(), file_source, ZIP_FL_OVERWRITE);
        if (idx < 0) {
          zip_source_free(file_source);
          throw std::runtime_error("failed to add file " + op.name + " to zip");
        }
        if (op.source_path == source_path) timing.media(idx);
        if (should_store_uncompressed(op.name)) {
          if (zip_set_file_compression(archive, idx, ZIP_CM_STORE, 0) < 0) {
            throw std::runtime_error("failed to set compression for " + op.name);
          }
        }
        svp::core::check_memory_limit("package.write.add_file.end", {
            {"entry", op.name},
            {"bytes", std::to_string(file_size)}
        });
      }
    }

    // 6. Close zip successfully
    svp::core::check_memory_limit("package.write.zip_close.begin", {
        {"package_path", package_path.string()},
        {"temp_path", temp_path.string()}
    });
    timing.watch_close(archive);
    timing.mark("register_entries");
    if (zip_close(archive) < 0) {
      throw std::runtime_error(std::string("failed to close zip file: ") + zip_strerror(archive));
    }
    guard.archive = nullptr;
    timing.mark("zip_finish");
    svp::core::check_memory_limit("package.write.zip_close.end", {
        {"package_path", package_path.string()},
        {"temp_path", temp_path.string()}
    });

    // 7. Atomic rename
    std::filesystem::rename(temp_path, package_path);
    guard.keep_file = true;
    timing.mark("rename");
    svp::core::check_memory_limit("package.write.complete", {
        {"package_path", package_path.string()}
    });
    return true;

  } catch (const std::exception& error) {
    svp::core::trace_memory_event("package.write.exception", {
        {"error", error.what()}
    });
    std::cerr << "write_package_skeleton error: " << error.what() << "\n";
    return false;
  }
}

}  // namespace svp::package
