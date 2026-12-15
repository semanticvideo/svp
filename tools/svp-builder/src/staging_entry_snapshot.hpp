#pragma once

// The exact bytes of staged files before a stage rewrites them, so a failed
// stage can put every one back as it was: a changed file gets its bytes back
// through a renamed temporary, an unchanged file is not written, and a file
// that did not exist is removed.

#include "svp/package/staged_file_replace.hpp"

#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace svp::builder {

class StagingEntrySnapshot {
 public:
  explicit StagingEntrySnapshot(std::filesystem::path staging_dir)
      : staging_dir_(std::move(staging_dir)) {}

  // Records `entry` (a file path relative to staging) as it is now; an entry
  // already recorded keeps its first record. Throws std::runtime_error when
  // an existing file cannot be read.
  void add(std::string_view entry) {
    const std::string key(entry);
    if (entries_.contains(key)) {
      return;
    }
    const std::filesystem::path path = staging_dir_ / key;
    if (!std::filesystem::exists(path)) {
      entries_.emplace(key, std::nullopt);
      return;
    }
    std::optional<std::string> bytes = read_file(path);
    if (!bytes.has_value()) {
      throw std::runtime_error("cannot read " + key);
    }
    entries_.emplace(key, std::move(bytes));
  }

  // Puts every recorded entry back, whatever happens to the others. Returns
  // the entries that could not be put back, separated by ", "; empty when all
  // were.
  [[nodiscard]] std::string restore() const {
    std::string failed;
    for (const auto& [entry, bytes] : entries_) {
      if (!restore_entry(staging_dir_ / entry, bytes)) {
        failed += (failed.empty() ? "" : ", ") + entry;
      }
    }
    return failed;
  }

 private:
  // The file's bytes, or nullopt when they cannot all be read. A failed read
  // ends the stream like the end of the file does, so the size decides.
  static std::optional<std::string> read_file(const std::filesystem::path& path) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error) {
      return std::nullopt;
    }
    std::ifstream input(path, std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    if (!input || bytes.size() != size) {
      return std::nullopt;
    }
    return bytes;
  }

  static bool restore_entry(const std::filesystem::path& path,
                            const std::optional<std::string>& bytes) {
    if (!bytes.has_value()) {
      std::error_code error;
      std::filesystem::remove(path, error);
      return !error;
    }
    if (read_file(path) == bytes) {
      return true;
    }
    try {
      svp::package::replace_staged_file(path, *bytes);
    } catch (const std::exception&) {
      return false;
    }
    return true;
  }

  std::filesystem::path staging_dir_;
  // nullopt for an entry that did not exist.
  std::map<std::string, std::optional<std::string>> entries_;
};

}  // namespace svp::builder
