#pragma once

// The smallest ISO BMFF file the transport accepts a sidecar in.

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <string_view>

namespace svp::validation::test {

inline void write_u32(std::ostream& output, std::uint32_t value) {
  const char bytes[] = {
      static_cast<char>(value >> 24U), static_cast<char>(value >> 16U),
      static_cast<char>(value >> 8U), static_cast<char>(value)};
  output.write(bytes, sizeof(bytes));
}

inline void write_test_container(const std::filesystem::path& path,
                                 std::string_view brand = "isom") {
  std::ofstream output(path, std::ios::binary);
  write_u32(output, 20);
  output.write("ftyp", 4);
  output.write(brand.data(), 4);
  write_u32(output, 0);
  output.write(brand.data(), 4);
  for (const char* type : {"moov", "mdat"}) {
    write_u32(output, 8);
    output.write(type, 4);
  }
}

}  // namespace svp::validation::test
