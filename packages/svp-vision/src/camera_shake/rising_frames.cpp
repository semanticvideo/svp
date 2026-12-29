#include "svp/vision/camera_shake/rising_frames.hpp"

#include <algorithm>
#include <cstddef>

namespace svp::vision::camera_shake {

std::vector<bool> rising_frames(const std::vector<std::optional<std::int64_t>>& times) {
  // From the last frame back, the length of the longest rising run of times
  // that starts at each timed frame: patience sorting, where tails[k] is the
  // latest start time of a run of k + 1 frames found so far.
  std::vector<std::size_t> run_from(times.size(), 0);
  std::vector<std::int64_t> tails;
  for (std::size_t f = times.size(); f-- > 0;) {
    if (!times[f]) continue;
    const auto place = std::lower_bound(tails.begin(), tails.end(), *times[f],
                                        [](std::int64_t tail, std::int64_t time) {
                                          return tail > time;
                                        });
    run_from[f] = static_cast<std::size_t>(place - tails.begin()) + 1;
    if (place == tails.end()) {
      tails.push_back(*times[f]);
    } else {
      *place = *times[f];
    }
  }
  // Forward, each frame that is later than the last one kept and still
  // starts a run as long as the frames left to keep: the first such frame
  // is the earliest decoded choice.
  std::vector<bool> kept(times.size(), false);
  std::size_t needed = tails.size();
  std::optional<std::int64_t> last;
  for (std::size_t f = 0; f < times.size() && needed > 0; ++f) {
    if (!times[f] || run_from[f] != needed || (last && *times[f] <= *last)) continue;
    kept[f] = true;
    last = times[f];
    --needed;
  }
  return kept;
}

}  // namespace svp::vision::camera_shake
