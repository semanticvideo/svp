#include "svp/vision/picture_health/visual_field.hpp"

#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/picture_health/picture_health_policy.hpp"

#include <cstddef>
#include <stdexcept>

namespace svp::vision::picture_health {
namespace {

using dense_scan::kRasterCells;
using dense_scan::kRasterHeight;
using dense_scan::kRasterWidth;

// Summed-area tables are one row and column larger than the raster.
constexpr int kStride = kRasterWidth + 1;

std::size_t at(int column, int row) { return static_cast<std::size_t>(row * kStride + column); }

template <typename Value>
std::vector<Value> summed_area(const std::vector<Value>& values) {
  std::vector<Value> sums(static_cast<std::size_t>(kStride * (kRasterHeight + 1)), Value{});
  for (int y = 0; y < kRasterHeight; ++y) {
    for (int x = 0; x < kRasterWidth; ++x) {
      sums[at(x + 1, y + 1)] = values[static_cast<std::size_t>(y * kRasterWidth + x)] +
                               sums[at(x + 1, y)] + sums[at(x, y + 1)] - sums[at(x, y)];
    }
  }
  return sums;
}

template <typename Value>
Value field_sum(const std::vector<Value>& sums, int x, int y) {
  return sums[at(x + kFieldCellsWide, y + kFieldCellsHigh)] -
         sums[at(x, y + kFieldCellsHigh)] - sums[at(x + kFieldCellsWide, y)] + sums[at(x, y)];
}

void require_raster(std::size_t size) {
  if (size != kRasterCells) {
    throw std::invalid_argument("a visual field mask must cover one scan raster");
  }
}

}  // namespace

FieldCount best_field(const std::vector<int>& marked, const std::vector<double>& weight) {
  require_raster(marked.size());
  require_raster(weight.size());
  const std::vector<int> cell_sums = summed_area(marked);
  const std::vector<double> weight_sums = summed_area(weight);
  FieldCount best;
  for (int y = 0; y + kFieldCellsHigh <= kRasterHeight; ++y) {
    for (int x = 0; x + kFieldCellsWide <= kRasterWidth; ++x) {
      const int cells = field_sum(cell_sums, x, y);
      if (cells > best.cells) best = FieldCount{cells, field_sum(weight_sums, x, y)};
    }
  }
  return best;
}

bool any_full_field(const std::vector<int>& marked) {
  require_raster(marked.size());
  const std::vector<int> sums = summed_area(marked);
  for (int y = 0; y + kFieldCellsHigh <= kRasterHeight; ++y) {
    for (int x = 0; x + kFieldCellsWide <= kRasterWidth; ++x) {
      if (field_sum(sums, x, y) == kFieldCells) return true;
    }
  }
  return false;
}

}  // namespace svp::vision::picture_health
