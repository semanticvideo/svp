#pragma once

#include <cstddef>
#include <cstdio>
#include <span>
#include <string>

namespace svp::progress {

// Source-bearing captures require an explicit private destination and are
// removed unless every byte is written and the stream closes successfully.
class MeasurementFile {
 public:
  MeasurementFile() = default;
  MeasurementFile(const MeasurementFile&) = delete;
  MeasurementFile& operator=(const MeasurementFile&) = delete;
  ~MeasurementFile();

  static bool available() noexcept;
  bool open();
  const std::string& name() const { return name_; }
  bool append(std::span<const std::byte> data);
  bool finish();
  void close() noexcept;

 private:
  int directory_ = -1;
  std::FILE* stream_ = nullptr;
  std::string name_;
  std::string pending_name_;
  bool failed_ = false;
};

}  // namespace svp::progress
