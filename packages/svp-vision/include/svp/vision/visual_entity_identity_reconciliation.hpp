#pragma once

#include "svp/vision/visual_entity_window_assembler.hpp"

#include <cstdint>
#include <vector>

namespace svp::vision::identity_reconciliation {

// Adjacent windows sample on the same cadence, but a window can start
// between two ticks of the previous window's grid, so their overlap samples
// may differ by less than one interval. Two samples less than half an
// interval apart show the same moment of the video: no sample of either
// window lies closer to the other. A zero interval accepts only equal times.
[[nodiscard]] bool samples_show_same_moment(
    std::int64_t left_us,
    std::int64_t right_us,
    std::int64_t sample_interval_us);

// Mean best box IoU over current regions in the overlap, each compared with
// the previous window's regions sampled at the same moment.
[[nodiscard]] double overlap_score(
    const std::vector<TrackedRegion>& previous,
    const std::vector<TrackedRegion>& current,
    std::int64_t overlap_start_us,
    std::int64_t sample_interval_us);

[[nodiscard]] double motion_group_reacquisition_score(
    const std::vector<TrackedRegion>& previous,
    const std::vector<TrackedRegion>& current,
    const VisualEntityWindowAssemblerOptions& options);

[[nodiscard]] double supported_reacquisition_score(
    const std::vector<TrackedRegion>& previous,
    const std::vector<TrackedRegion>& current,
    const VisualEntityWindowAssemblerOptions& options);

}  // namespace svp::vision::identity_reconciliation
