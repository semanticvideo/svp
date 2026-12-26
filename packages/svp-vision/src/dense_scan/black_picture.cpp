#include "svp/vision/dense_scan/black_picture.hpp"

#include "svp/vision/dense_scan/dense_scan_policy.hpp"

namespace svp::vision::dense_scan {
namespace {

constexpr std::uint64_t kPercent = 100;

}  // namespace

std::uint32_t black_cells(const FrameSignals& signals) {
  return cells_at_or_below(signals.luma_histogram, kBlackLumaCeilingCode);
}

bool is_black_picture(std::uint32_t cells) {
  return static_cast<std::uint64_t>(cells) * kPercent >=
         static_cast<std::uint64_t>(kBlackAreaPercent) * kRasterCells;
}

}  // namespace svp::vision::dense_scan
