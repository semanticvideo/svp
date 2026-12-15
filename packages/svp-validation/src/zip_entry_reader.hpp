#pragma once

// Sequential reader of one package ZIP entry, shared by the block stream
// traversal and the embedding vector reader.

#include <zip.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace svp::validation {

// Opens a package for reading several of its entries. Throws
// std::runtime_error when it is not a readable archive.
[[nodiscard]] std::shared_ptr<zip_t> open_zip_archive(const std::filesystem::path& package_path);

class ZipEntryReader {
 public:
  // Throws std::runtime_error when the archive or entry cannot be opened.
  ZipEntryReader(const std::filesystem::path& package_path, std::string_view entry);
  ZipEntryReader(std::shared_ptr<zip_t> archive, std::string_view entry);

  [[nodiscard]] std::uint64_t size() const;
  [[nodiscard]] bool is_stored() const noexcept;

  // Reads exactly byte_count bytes; false with error_message otherwise.
  bool read_exact(std::byte* output, std::size_t byte_count, std::string& error_message);

  // Reads and discards byte_count bytes.
  bool skip(std::uint64_t byte_count, std::string& error_message);

 private:
  struct FileDeleter {
    void operator()(zip_file_t* file) const noexcept;
  };

  std::shared_ptr<zip_t> archive_;
  std::unique_ptr<zip_file_t, FileDeleter> file_;
  zip_stat_t stat_{};
};

}  // namespace svp::validation
