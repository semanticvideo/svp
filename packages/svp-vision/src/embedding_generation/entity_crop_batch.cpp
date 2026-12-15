// Owned by Wave 2 area C (entity primary crops).
#include "svp/vision/entity_crop_batch.hpp"

#include "svp/vision/entity_crop_cut.hpp"

#include <algorithm>
#include <atomic>
#include <future>
#include <map>
#include <optional>
#include <tuple>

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

// Groups in first-job order, each listing its jobs in job order.
std::vector<std::vector<std::size_t>> group_jobs(std::span<const EntityCropJob> jobs) {
  std::vector<std::vector<std::size_t>> groups;
  std::map<DecodeKey, std::size_t> group_of;
  for (std::size_t index = 0; index < jobs.size(); ++index) {
    const auto [entry, inserted] = group_of.try_emplace(decode_key(jobs[index]), groups.size());
    if (inserted) groups.emplace_back();
    groups[entry->second].push_back(index);
  }
  return groups;
}

// The decoded frames of one decode, by the job's output position: every
// output of a window replay, the one frame of a seek.
std::vector<ColorRasterFrame> decode_for(const EntityCropJob& job,
                                         const EntityCropFrameSource& frames) {
  if (const auto* window = std::get_if<EntityCropWindowReplay>(&job.decode)) {
    return frames.decode_window(window->timestamps_us, job.raster_width, job.raster_height);
  }
  std::vector<ColorRasterFrame> decoded;
  if (auto frame = frames.decode_seek(std::get<EntityCropSampleSeek>(job.decode).seek_us,
                                      job.raster_width, job.raster_height)) {
    decoded.push_back(std::move(*frame));
  }
  return decoded;
}

std::optional<EntityCropPixels> crop_from(const std::vector<ColorRasterFrame>& decoded,
                                          const EntityCropJob& job) {
  std::size_t position = 0;
  if (const auto* window = std::get_if<EntityCropWindowReplay>(&job.decode)) {
    position = window->output_ordinal;
  }
  if (position >= decoded.size()) return std::nullopt;
  return cut_entity_crop(decoded[position], job);
}

}  // namespace

std::vector<std::size_t> run_entity_crop_batch(
    std::span<const EntityCropJob> jobs, const EntityCropFrameSource& frames,
    const EntityCropBatchExecution& execution,
    const std::function<void(std::size_t job_index, EntityCropPixels&& pixels)>& on_crop) {
  const auto groups = group_jobs(jobs);
  std::vector<char> cropped(jobs.size(), 0);
  std::atomic<std::size_t> next{0};

  const auto run_groups = [&](bool additional_lane) {
    try {
      while (true) {
        if (additional_lane && execution.can_start_parallel_group &&
            !execution.can_start_parallel_group()) {
          return;
        }
        const std::size_t group_index = next.fetch_add(1);
        if (group_index >= groups.size()) return;
        const auto& group = groups[group_index];
        // One decode serves the group. Its frames are released before any
        // retry decodes again.
        std::vector<std::size_t> retry;
        {
          const std::vector<ColorRasterFrame> shared = decode_for(jobs[group.front()], frames);
          for (const std::size_t index : group) {
            if (auto crop = crop_from(shared, jobs[index])) {
              cropped[index] = 1;
              on_crop(index, std::move(*crop));
            } else {
              retry.push_back(index);
            }
          }
        }
        // A frame the shared decode did not supply is decoded again for
        // that job alone, keeping its winning box.
        for (const std::size_t index : retry) {
          if (auto crop = crop_from(decode_for(jobs[index], frames), jobs[index])) {
            cropped[index] = 1;
            on_crop(index, std::move(*crop));
          }
        }
      }
    } catch (...) {
      next.store(groups.size());
      throw;
    }
  };

  const std::size_t lanes =
      std::clamp(execution.parallel_groups, std::size_t{1}, std::max<std::size_t>(1, groups.size()));
  std::vector<std::future<void>> workers;
  workers.reserve(lanes - 1);
  for (std::size_t lane = 1; lane < lanes; ++lane) {
    workers.push_back(std::async(std::launch::async, run_groups, true));
  }
  run_groups(false);
  for (auto& worker : workers) worker.get();

  std::vector<std::size_t> missing;
  for (std::size_t index = 0; index < jobs.size(); ++index) {
    if (cropped[index] == 0) missing.push_back(index);
  }
  return missing;
}

}  // namespace svp::vision
