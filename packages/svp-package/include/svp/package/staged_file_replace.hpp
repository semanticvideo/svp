#pragma once

// Replaces one staged file through a temporary file renamed into place, so a
// failure leaves the file exactly as it was and no reader sees part of one.

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace svp::package {

// Makes `path` hold `bytes`. Its directory must exist. Throws
// std::runtime_error, leaving `path` unchanged and no temporary file, when
// the bytes cannot be written or the file cannot be replaced.
inline void replace_staged_file(const std::filesystem::path& path, std::string_view bytes) {
  std::filesystem::path temporary = path;
  temporary += ".replace.tmp";
  const auto fail = [&](const std::string& reason) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    throw std::runtime_error(reason);
  };
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.close();
    if (!output) {
      fail("cannot write " + path.string());
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error) {
    fail("cannot replace " + path.string() + ": " + error.message());
  }
}

}  // namespace svp::package
