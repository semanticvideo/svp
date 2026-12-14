#pragma once

#include <zip.h>

#include <chrono>
#include <filesystem>
#include <string_view>

namespace svp::package {

// Diagnostic only. Never write measurements to staging, the manifest or ZIP.
// Each event ends the named operation. CPU and disk counters are cumulative
// for the process so that adjacent samples can be differenced.
class PackageMeasure {
 public:
  PackageMeasure(std::string_view stage, const std::filesystem::path& output);
  ~PackageMeasure();
  void mark(std::string_view step) noexcept;
  void media(zip_int64_t index) { media_index_ = index; }
  void watch_close(zip_t* archive);

 private:
  static void progress(zip_t*, double fraction, void* context) noexcept;

  using Clock = std::chrono::steady_clock;
  std::string_view stage_;
  std::filesystem::path directory_;
  Clock::time_point last_;
  zip_int64_t media_index_ = -1;
  double begin_{}, end_{};
  bool entered_{}, left_{};
};

}  // namespace svp::package
