#pragma once

// Placements of the 10-degree visual field (kFieldCellsWide x
// kFieldCellsHigh cells, picture_health_policy.hpp) on the dense scan raster.
// Area rules that name "one visual field" mean one such contiguous placement,
// not the same number of cells scattered over the picture.

#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/picture_health/picture_health_policy.hpp"

#include <cstddef>
#include <vector>

namespace svp::vision::picture_health {

// Every position the field's top-left cell can take with the whole field on
// the raster, numbered row by row.
inline constexpr int kFieldPlacementsWide = dense_scan::kRasterWidth - kFieldCellsWide + 1;
inline constexpr int kFieldPlacementsHigh = dense_scan::kRasterHeight - kFieldCellsHigh + 1;
inline constexpr std::size_t kFieldPlacements =
    static_cast<std::size_t>(kFieldPlacementsWide) * kFieldPlacementsHigh;

// Sums of a raster-sized mask, and of per-cell weights, over any placement.
class FieldSums {
 public:
  FieldSums(const std::vector<int>& marked, const std::vector<double>& weight);

  [[nodiscard]] int cells(std::size_t placement) const;
  [[nodiscard]] double weight(std::size_t placement) const;

 private:
  std::vector<int> cell_sums_;
  std::vector<double> weight_sums_;
};

// Whether some placement has every cell marked.
[[nodiscard]] bool any_full_field(const std::vector<int>& marked);

}  // namespace svp::vision::picture_health
