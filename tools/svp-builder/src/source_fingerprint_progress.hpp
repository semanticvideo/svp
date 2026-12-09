#pragma once

// Progress for the build's source fingerprint: the source_fingerprint stage
// (build_progress.hpp) while the whole source is hashed through BLAKE3 for
// the recovery journal (svp/exec/source_fingerprint.hpp). On a multi-GB
// source that hash takes seconds, and without a stage a `--progress json`
// reader would see nothing between the media probe and the next stage.

#include "progress_stage_scope.hpp"

#include "svp/builder/build_progress.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

namespace svp::builder {

// The least time between two stage_progress events while the source is
// hashed. Hashing reads at disk speed, so a reader is told how far it has
// come a couple of times a second, never once per read: a 6 GB source that
// hashes in about 8 s reports about 16 steps.
inline constexpr std::chrono::milliseconds kSourceFingerprintProgressInterval{500};

// The source_fingerprint stage for a source of `total_bytes`:
//   - start(): stage_started, then a stage_progress at 0;
//   - hashed(bytes): `bytes` more have been hashed. A stage_progress in
//     "bytes" (`current` the bytes hashed so far, `total` the source's
//     size, raised to `current` if the file grew) at most once per
//     kSourceFingerprintProgressInterval;
//   - complete(): a last stage_progress when the bytes hashed changed since
//     the last one, then stage_completed, or stage_failed when the build
//     was cancelled;
//   - fail(why): stage_failed;
//   - the destructor fails a stage still open (the hash threw).
// Thread-safe. Nothing here passes on what the sink or a hook throws, so
// reporting never fails the hash.
class SourceFingerprintProgress {
 public:
  using Clock = std::chrono::steady_clock;

  struct Hooks {
    // Whether the build was cancelled; when it was, the stage fails.
    std::function<bool()> cancelled;
    // Clock::now when unset.
    std::function<Clock::time_point()> now;
  };

  SourceFingerprintProgress(BuildProgressSink* sink, std::uint64_t total_bytes,
                            Hooks hooks = {});

  void start();
  void hashed(std::uint64_t bytes);
  void complete();
  void fail(const std::string& why);

 private:
  void emit_progress_locked(Clock::time_point now);
  [[nodiscard]] Clock::time_point now_locked();

  Hooks hooks_;
  ProgressStageScope stage_;
  std::mutex mutex_;
  std::uint64_t total_;
  std::uint64_t current_ = 0;
  std::uint64_t last_emitted_ = 0;
  Clock::time_point last_emitted_at_{};
};

}  // namespace svp::builder
