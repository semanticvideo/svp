#include "svp/exec/worker/stall_guard.hpp"

#include "svp/exec/worker/worker_error.hpp"

#include <utility>

namespace svp::exec::worker {

StallGuard::StallGuard(std::chrono::milliseconds limit, std::function<void()> cut,
                       std::string peer)
    : limit_(limit), cut_(std::move(cut)), peer_(std::move(peer)), watcher_([this] { watch(); }) {}

StallGuard::~StallGuard() {
  {
    const std::lock_guard lock(mutex_);
    stop_ = true;
  }
  changed_.notify_all();
  watcher_.join();
}

void StallGuard::watch() {
  std::unique_lock lock(mutex_);
  while (!stop_) {
    if (!armed_ || paused_ > 0 || stalled_) {
      changed_.wait(lock);
      continue;
    }
    const std::uint64_t call = call_;
    if (changed_.wait_until(lock, deadline_, [&] {
          return stop_ || !armed_ || paused_ > 0 || call_ != call;
        })) {
      continue;
    }
    stalled_ = true;
    lock.unlock();
    if (cut_) {
      cut_();
    }
    lock.lock();
  }
}

void StallGuard::begin() {
  {
    const std::lock_guard lock(mutex_);
    if (stalled_) {
      throw_stalled();
    }
    armed_ = true;
    ++call_;
    deadline_ = std::chrono::steady_clock::now() + limit_;
  }
  changed_.notify_all();
}

void StallGuard::end() {
  {
    const std::lock_guard lock(mutex_);
    armed_ = false;
  }
  changed_.notify_all();
}

bool StallGuard::stalled() const {
  const std::lock_guard lock(mutex_);
  return stalled_;
}

void StallGuard::throw_stalled() const {
  throw WorkerError(WorkerErrorCode::io,
                    peer_ + " stalled: nothing moved for " +
                        std::to_string(std::chrono::duration_cast<std::chrono::seconds>(limit_).count()) +
                        " s, so the connection was cut");
}

std::optional<Frame> StallGuard::read(FrameReader& reader) {
  begin();
  std::optional<Frame> frame;
  try {
    frame = reader.read();
  } catch (...) {
    end();
    if (stalled()) {
      throw_stalled();
    }
    throw;
  }
  end();
  if (stalled()) {
    throw_stalled();
  }
  return frame;
}

void StallGuard::write(FrameWriter& writer, const Frame& frame) {
  begin();
  try {
    writer.write(frame);
  } catch (...) {
    end();
    if (stalled()) {
      throw_stalled();
    }
    throw;
  }
  end();
  if (stalled()) {
    throw_stalled();
  }
}

StallGuard::Pause::Pause(StallGuard& guard) : guard_(guard) {
  {
    const std::lock_guard lock(guard_.mutex_);
    ++guard_.paused_;
  }
  guard_.changed_.notify_all();
}

StallGuard::Pause::~Pause() {
  {
    const std::lock_guard lock(guard_.mutex_);
    --guard_.paused_;
    // A wait that began paused is timed from now on.
    guard_.deadline_ = std::chrono::steady_clock::now() + guard_.limit_;
    ++guard_.call_;
  }
  guard_.changed_.notify_all();
}

}  // namespace svp::exec::worker
