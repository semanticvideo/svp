#pragma once

// Placements of the 10-degree visual field (kFieldCellsWide x
// kFieldCellsHigh cells, picture_health_policy.hpp) on the dense scan raster.
// Area rules that name "one visual field" mean one such contiguous placement,
// not the same number of cells scattered over the picture.

#include <vector>

namespace svp::vision::picture_health {

struct FieldCount {
  int cells = 0;
  // Sum of the weights of the marked cells in the placement.
  double weight = 0.0;
};

// The placement holding the most marked cells of a raster-sized mask, with
// the sum of their weights. The first such placement in raster order wins a
// tie.
[[nodiscard]] FieldCount best_field(const std::vector<int>& marked,
                                    const std::vector<double>& weight);

// Whether some placement has every cell marked.
[[nodiscard]] bool any_full_field(const std::vector<int>& marked);

}  // namespace svp::vision::picture_health
