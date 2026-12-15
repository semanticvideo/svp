#include "zip_entry_reader.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace svp::validation {
namespace {

// Discard buffer for skip(); any size works, this one keeps the stack small.
constexpr std::size_t kSkipBufferBytes = 64 * 1024;

std::string zip_error_message(int error_code) {
  zip_error_t error;
  zip_error_init_with_code(&error, error_code);
  std::string message = zip_error_strerror(&error);
  zip_error_fini(&error);
  return message;
}

}  // namespace

std::shared_ptr<zip_t> open_zip_archive(const std::filesystem::path& package_path) {
  int error_code = ZIP_ER_OK;
  zip_t* archive = zip_open(package_path.string().c_str(), ZIP_RDONLY, &error_code);
  if (archive == nullptr) {
    throw std::runtime_error(zip_error_message(error_code));
  }
  return {archive, zip_discard};
}

void ZipEntryReader::FileDeleter::operator()(zip_file_t* file) const noexcept {
  if (file != nullptr) {
    zip_fclose(file);
  }
}

ZipEntryReader::ZipEntryReader(const std::filesystem::path& package_path,
                               std::string_view entry)
    : ZipEntryReader(open_zip_archive(package_path), entry) {}

ZipEntryReader::ZipEntryReader(std::shared_ptr<zip_t> archive, std::string_view entry)
    : archive_(std::move(archive)) {
  zip_stat_init(&stat_);
  if (zip_stat(archive_.get(), std::string{entry}.c_str(), 0, &stat_) != 0) {
    throw std::runtime_error(zip_strerror(archive_.get()));
  }

  file_.reset(zip_fopen(archive_.get(), std::string{entry}.c_str(), 0));
  if (!file_) {
    throw std::runtime_error(zip_strerror(archive_.get()));
  }
}

std::uint64_t ZipEntryReader::size() const {
  if ((stat_.valid & ZIP_STAT_SIZE) == 0) {
    throw std::runtime_error("ZIP entry size is unavailable");
  }
  return stat_.size;
}

bool ZipEntryReader::is_stored() const noexcept {
  return (stat_.valid & ZIP_STAT_COMP_METHOD) != 0 && stat_.comp_method == ZIP_CM_STORE;
}

bool ZipEntryReader::read_exact(std::byte* output,
                                std::size_t byte_count,
                                std::string& error_message) {
  std::size_t offset = 0;
  while (offset < byte_count) {
    const auto bytes_read = zip_fread(file_.get(), output + offset, byte_count - offset);
    if (bytes_read < 0) {
      error_message = zip_file_strerror(file_.get());
      return false;
    }
    if (bytes_read == 0) {
      error_message = "ZIP entry ended before declared SVPB block range.";
      return false;
    }
    offset += static_cast<std::size_t>(bytes_read);
  }
  return true;
}

bool ZipEntryReader::skip(std::uint64_t byte_count, std::string& error_message) {
  std::array<std::byte, kSkipBufferBytes> buffer{};
  while (byte_count > 0) {
    const auto chunk = static_cast<std::size_t>(
        std::min<std::uint64_t>(byte_count, buffer.size()));
    if (!read_exact(buffer.data(), chunk, error_message)) {
      return false;
    }
    byte_count -= chunk;
  }
  return true;
}

}  // namespace svp::validation
