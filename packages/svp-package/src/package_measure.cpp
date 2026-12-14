#include "package_measure.hpp"

#include "svp/progress/measurement_log.hpp"

#include <nlohmann/json.hpp>
#include <ctime>
#include <sys/resource.h>
#ifdef __APPLE__
#include <libproc.h>
#include <sys/sysctl.h>
#include <unistd.h>
#endif

namespace svp::package {

PackageMeasure::PackageMeasure(std::string_view stage, const std::filesystem::path& output) {
  if (!svp::progress::measurement_enabled() || stage.empty()) return;
  last_ = Clock::now();
  directory_ = output.has_parent_path() ? output.parent_path() : ".";
  stage_ = stage;
  mark("start");
}

PackageMeasure::~PackageMeasure() { mark("end"); }

void PackageMeasure::mark(std::string_view step) noexcept {
  if (stage_.empty()) return;
  try {
    const auto now = Clock::now();
    nlohmann::json row{{"stage", stage_}, {"step", step},
                       {"seconds", std::chrono::duration<double>(now - last_).count()}};
    last_ = now;
    std::error_code error;
    const auto space = std::filesystem::space(directory_, error);
    if (!error) row["available_bytes"] = space.available;
    timespec thread_cpu{};
    if (::clock_gettime(CLOCK_THREAD_CPUTIME_ID, &thread_cpu) == 0) {
      using namespace std::chrono;
      row["thread_s"] = duration<double>(
          seconds(thread_cpu.tv_sec) + nanoseconds(thread_cpu.tv_nsec)).count();
    }
    rusage usage{};
    if (::getrusage(RUSAGE_SELF, &usage) == 0) {
      using namespace std::chrono;
      const auto seconds_of = [](timeval t) {
        return duration<double>(seconds(t.tv_sec) + microseconds(t.tv_usec)).count();
      };
      row["user_s"] = seconds_of(usage.ru_utime);
      row["system_s"] = seconds_of(usage.ru_stime);
    }
#ifdef __APPLE__
    // Darwin DISPATCH_MEMORYPRESSURE_* level, as in worker host facts.
    int pressure{};
    std::size_t size = sizeof(pressure);
    if (::sysctlbyname("kern.memorystatus_vm_pressure_level", &pressure, &size, nullptr, 0) == 0)
      row["memory_pressure"] = pressure;
    rusage_info_v2 io{};
    if (::proc_pid_rusage(::getpid(), RUSAGE_INFO_V2, reinterpret_cast<rusage_info_t*>(&io)) == 0) {
      row["disk_read_bytes"] = io.ri_diskio_bytesread;
      row["disk_write_bytes"] = io.ri_diskio_byteswritten;
    }
#endif
    svp::progress::measurement_log("package_step", row.dump());
  } catch (...) {
    // Diagnostics must not affect the writer or throw through a C callback.
  }
}

void PackageMeasure::watch_close(zip_t* archive) {
  if (stage_.empty() || media_index_ < 0) return;
  const auto count = zip_get_num_entries(archive, 0);
  if (count <= media_index_) return;
  // The pinned libzip zip_close assigns one equal progress interval per
  // entry, in insertion order for this new archive. Request every change so
  // neither edge of the original media interval is skipped. Observe only.
  begin_ = static_cast<double>(media_index_) / count;
  end_ = static_cast<double>(media_index_ + 1) / count;
  constexpr double kEveryProgressChange = 0.0;
  (void)zip_register_progress_callback_with_state(archive, kEveryProgressChange, progress,
                                                  nullptr, this);
}

void PackageMeasure::progress(zip_t*, double fraction, void* context) noexcept {
  auto& timer = *static_cast<PackageMeasure*>(context);
  if (!timer.entered_ && fraction >= timer.begin_) {
    timer.entered_ = true;
    timer.mark("zip_before_media");
  }
  if (!timer.left_ && fraction >= timer.end_) {
    timer.left_ = true;
    timer.mark("zip_media");
  }
}

}  // namespace svp::package
