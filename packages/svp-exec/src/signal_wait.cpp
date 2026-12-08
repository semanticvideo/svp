#include "svp/exec/signal_wait.hpp"

#include <cerrno>
#include <system_error>

#if defined(__APPLE__)
#include <sys/event.h>
#include <unistd.h>
#endif

namespace svp::exec {
#if defined(__APPLE__)
namespace {

// A signal the process ignores (SIG_IGN, as a shell gives a background job
// for SIGINT) is reported by the kqueue although sigwait never returned it.
bool ignored(int signal) {
  struct sigaction current {};
  return sigaction(signal, nullptr, &current) == 0 && current.sa_handler == SIG_IGN;
}

}  // namespace
#endif

SignalWait::SignalWait(std::initializer_list<int> signals) : signals_(signals) {
  sigemptyset(&set_);
  for (const int signal : signals_) {
    sigaddset(&set_, signal);
  }
#if defined(__APPLE__)
  queue_ = ::kqueue();
  if (queue_ < 0) {
    throw std::system_error(errno, std::generic_category(), "kqueue");
  }
  std::vector<struct kevent> changes(signals_.size());
  for (std::size_t index = 0; index < signals_.size(); ++index) {
    EV_SET(&changes[index], static_cast<uintptr_t>(signals_[index]), EVFILT_SIGNAL, EV_ADD, 0, 0,
           nullptr);
  }
  if (::kevent(queue_, changes.data(), static_cast<int>(changes.size()), nullptr, 0, nullptr) < 0) {
    const int error = errno;
    ::close(queue_);
    throw std::system_error(error, std::generic_category(), "kevent EVFILT_SIGNAL");
  }
  // Read after the kqueue is set up, so no signal falls between the two. The
  // kqueue never reports these, so next() returns them first.
  sigset_t pending;
  sigemptyset(&pending);
  if (sigpending(&pending) == 0) {
    for (const int signal : signals_) {
      if (sigismember(&pending, signal) == 1) {
        early_.push_back(signal);
      }
    }
  }
#endif
}

SignalWait::~SignalWait() {
#if defined(__APPLE__)
  if (queue_ >= 0) {
    ::close(queue_);
  }
#endif
}

int SignalWait::next() {
#if defined(__APPLE__)
  if (!early_.empty()) {
    const int signal = early_.front();
    early_.erase(early_.begin());
    return signal;
  }
  while (true) {
    struct kevent event {};
    const int count = ::kevent(queue_, nullptr, 0, &event, 1, nullptr);
    if (count == 1 && event.filter == EVFILT_SIGNAL) {
      const int signal = static_cast<int>(event.ident);
      if (!ignored(signal)) {
        return signal;
      }
      continue;
    }
    if (count < 0 && errno != EINTR) {
      throw std::system_error(errno, std::generic_category(), "kevent");
    }
  }
#else
  while (true) {
    int signal = 0;
    if (sigwait(&set_, &signal) == 0) {
      return signal;
    }
  }
#endif
}

}  // namespace svp::exec
