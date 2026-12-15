// Owned by Wave 2 area C (entity primary crops).
#include "svp/vision/entity_crop_decode_groups.hpp"

#include <cstdint>
#include <map>
#include <tuple>
#include <variant>

namespace svp::vision {
namespace {

// Jobs decoded together: the same tracking window, or the same seek time, at
// the same raster.
using DecodeKey = std::tuple<int, std::int64_t, int, int>;
constexpr int kWindowReplayKey = 0;
constexpr int kSampleSeekKey = 1;

DecodeKey decode_key(const EntityCropJob& job) {
  if (const auto* window = std::get_if<EntityCropWindowReplay>(&job.decode)) {
    return {kWindowReplayKey, static_cast<std::int64_t>(window->window_index), job.raster_width,
            job.raster_height};
  }
  return {kSampleSeekKey, std::get<EntityCropSampleSeek>(job.decode).seek_us, job.raster_width,
          job.raster_height};
}

}  // namespace

std::vector<std::vector<std::size_t>> entity_crop_decode_groups(
    std::span<const EntityCropJob> jobs) {
  std::vector<std::vector<std::size_t>> groups;
  std::map<DecodeKey, std::size_t> group_of;
  for (std::size_t index = 0; index < jobs.size(); ++index) {
    const auto [entry, inserted] = group_of.try_emplace(decode_key(jobs[index]), groups.size());
    if (inserted) groups.emplace_back();
    groups[entry->second].push_back(index);
  }
  return groups;
}

}  // namespace svp::vision
