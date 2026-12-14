#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>

namespace svp::progress::detail {

// Process-wide diagnostic memory budget, including payloads in flight.
inline constexpr std::size_t kCaptureQueueBytes = 64 * 1024 * 1024;
// Bound the wait for diagnostic writes at build completion. The same bound
// keeps concurrent writers from backing up behind a stalled capture volume.
inline constexpr std::chrono::seconds kCaptureDrainLimit{2};
inline std::atomic<bool> capture_disk_stalled = false;

}  // namespace svp::progress::detail
