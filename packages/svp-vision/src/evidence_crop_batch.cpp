#include "svp/vision/evidence_crop_work.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <unistd.h>

namespace svp::vision {
namespace {

// Each output has its own live FFmpeg filter chain and MJPEG encoder.
// Bound their fan-out per source decoder and the size of the command line.
constexpr std::size_t kMaxOutputsPerSeekProcess = 16;

using SeekGroup = std::vector<std::size_t>;

std::vector<SeekGroup> group_crop_jobs(std::span<const EvidenceCropJob> jobs) {
  std::vector<SeekGroup> groups;
  std::unordered_map<std::int64_t, std::size_t> open_groups;
  for (std::size_t i = 0; i < jobs.size(); ++i) {
    const auto [entry, inserted] = open_groups.try_emplace(jobs[i].seek_us, groups.size());
    if (inserted) {
      groups.emplace_back();
    }
    auto& group = groups[entry->second];
    group.push_back(i);
    if (group.size() == kMaxOutputsPerSeekProcess) {
      open_groups.erase(entry);
    }
  }
  return groups;
}

EvidenceCropJobOutcome read_crop(const std::filesystem::path& ffmpeg_path,
                                 const PpOcrSession& session,
                                 const PpOcrOptions& options,
                                 const EvidenceCropImageOutput& output, bool limit_threads,
                                 const EvidenceCropScratch* retained_images) {
  const auto& [job, path] = output;
  EvidenceCropJobOutcome outcome;
  outcome.ordinal = job.ordinal;
  if (retained_images) {
    std::error_code error;
    if (std::filesystem::file_size(path, error) == 0 || error) return outcome;
  } else {
    std::ifstream file(path, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(file)),
                            std::istreambuf_iterator<char>());
    if ((!file && !file.eof()) || bytes.empty()) return outcome;
    outcome.image.resize(bytes.size());
    std::memcpy(outcome.image.data(), bytes.data(), bytes.size());
  }
  outcome.extracted = true;
  outcome.roi = reread_evidence_crop(
      session, options,
      decode_evidence_crop_image(ffmpeg_path, path, job.width, job.height, "", job.seek_us,
                                 limit_threads));
  if (retained_images) std::filesystem::rename(path, retained_images->image_path(job.ordinal));
  return outcome;
}

}  // namespace

EvidenceCropScratch::EvidenceCropScratch(const std::filesystem::path& parent) {
  std::string pattern = (parent / "svp-crops-XXXXXX").string();
  if (::mkdtemp(pattern.data()) == nullptr) {
    throw std::runtime_error("Could not create evidence crop scratch under " + parent.string());
  }
  path_ = std::move(pattern);
}

EvidenceCropScratch::~EvidenceCropScratch() {
  std::error_code ignored;
  std::filesystem::remove_all(path_, ignored);
}

std::filesystem::path EvidenceCropScratch::image_path(std::uint64_t ordinal) const {
  return path_ / std::to_string(ordinal);
}

EvidenceCropJobOutcome run_evidence_crop_job(const std::filesystem::path& ffmpeg_path,
                                             const std::filesystem::path& source_path,
                                             const PpOcrSession& session,
                                             const PpOcrOptions& options,
                                             const EvidenceCropJob& job,
                                             const std::filesystem::path& scratch_path) {
  struct RemoveScratch {
    const std::filesystem::path& path;
    ~RemoveScratch() {
      std::error_code ignored;
      std::filesystem::remove(path, ignored);
    }
  } remove_scratch{scratch_path};

  std::string error;
  if (!extract_evidence_crop_image(ffmpeg_path, source_path, job, scratch_path, error)) {
    EvidenceCropJobOutcome outcome;
    outcome.ordinal = job.ordinal;
    return outcome;
  }
  return read_crop(ffmpeg_path, session, options, {job, scratch_path}, false, nullptr);
}

std::vector<EvidenceCropJobOutcome> run_evidence_crop_batch(
    const std::filesystem::path& ffmpeg_path,
    const std::filesystem::path& source_path,
    const PpOcrSession& session,
    const PpOcrOptions& options,
    std::span<const EvidenceCropJob> jobs,
    const std::filesystem::path& scratch_parent,
    const EvidenceCropBatchExecution& execution) {
  if (jobs.empty()) {
    return {};
  }
  const EvidenceCropScratch scratch(scratch_parent);
  const auto groups = group_crop_jobs(jobs);
  std::vector<EvidenceCropJobOutcome> outcomes(jobs.size());
  std::atomic<std::size_t> next{0};
  std::mutex progress_mutex;
  std::size_t completed = 0;
  if (execution.on_progress) {
    execution.on_progress(0, jobs.size());
  }

  const auto run_groups = [&](bool additional_lane) {
    try {
      while (true) {
        if (execution.check_cancelled) execution.check_cancelled();
        if (additional_lane && execution.can_start_parallel_group &&
            !execution.can_start_parallel_group()) return;
        const auto index = next.fetch_add(1);
        if (index >= groups.size()) return;
        const auto& group = groups[index];
        std::vector<EvidenceCropImageOutput> outputs;
        outputs.reserve(group.size());
        for (const auto i : group) {
          const auto& job = jobs[i];
          outputs.push_back({job, scratch.path() / (std::to_string(i) + "." + job.image_format)});
        }
        const bool shared_extracted = outputs.size() > 1 &&
            extract_evidence_crop_images(ffmpeg_path, source_path, outputs, true);
        for (std::size_t j = 0; j < group.size(); ++j) {
          if (execution.check_cancelled) execution.check_cancelled();
          const auto& output = outputs[j];
          bool extracted = shared_extracted;
          if (!extracted) {
            // A failed multi-output invocation may have written some files.
            // Retry each job with the same clean scratch semantics as before.
            std::error_code ignored;
            std::filesystem::remove(output.path, ignored);
            std::string error;
            extracted = extract_evidence_crop_image(ffmpeg_path, source_path, output.job,
                                                     output.path, error, true);
          }
          auto& outcome = outcomes[group[j]];
          outcome.ordinal = output.job.ordinal;
          if (extracted) {
            outcome = read_crop(ffmpeg_path, session, options, output, true,
                                 execution.retained_images);
          }
          if (execution.on_progress) {
            std::scoped_lock guard(progress_mutex);
            execution.on_progress(++completed, jobs.size());
          }
        }
        // Retain only encoded bytes and ROI results once the group is done.
        for (const auto& output : outputs) {
          std::error_code ignored;
          std::filesystem::remove(output.path, ignored);
        }
      }
    } catch (...) {
      next.store(groups.size());
      throw;
    }
  };

  {
    const auto lanes = std::clamp(execution.parallel_groups, std::size_t{1}, groups.size());
    std::vector<std::future<void>> workers;
    workers.reserve(lanes - 1);
    for (std::size_t i = 1; i < lanes; ++i) {
      workers.push_back(std::async(std::launch::async, run_groups, true));
    }
    run_groups(false);
    for (auto& worker : workers) {
      worker.get();
    }
  }
  return outcomes;
}

}  // namespace svp::vision
