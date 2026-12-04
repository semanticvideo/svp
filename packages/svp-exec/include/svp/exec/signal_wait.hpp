#pragma once

// Waits on one thread for signals sent to this process, such as SIGINT or
// SIGTERM, and reports each one that was sent. A signal the process ignores
// (SIG_IGN) is reported only where sigwait reports it: on Linux, not on
// macOS. The caller blocks the signals in every thread
// (pthread_sigmask) before any other thread starts, then constructs this,
// so no signal goes to a handler or default action. One per process: every
// waiter in a process is told of every signal.
//
// On macOS, sigwait also returns when the process is resumed after a stop
// (SIGSTOP, then SIGCONT), reporting the lowest signal of its set although
// none was sent; a process that waits for SIGINT would take a freeze and
// resume for an interrupt. There this waits on a kqueue instead, which
// reports only signals sent. A reported signal stays in the pending set,
// which changes nothing while it is blocked; a child process starts with
// none pending. Elsewhere it is sigwait.

#include <csignal>
#include <initializer_list>
#include <vector>

namespace svp::exec {

class SignalWait {
 public:
  // `signals` must already be blocked in every thread. Throws
  // std::system_error when the wait cannot be set up.
  explicit SignalWait(std::initializer_list<int> signals);
  ~SignalWait();
  SignalWait(const SignalWait&) = delete;
  SignalWait& operator=(const SignalWait&) = delete;

  // Blocks until one of the signals is sent, and returns it. A signal sent
  // before construction and still pending is returned first; one sent while
  // this is constructed may be returned twice (macOS). One thread at a time.
  [[nodiscard]] int next();

 private:
  std::vector<int> signals_;
  // Pending at construction (macOS), returned before any other.
  std::vector<int> early_;
  sigset_t set_{};
  int queue_ = -1;
};

}  // namespace svp::exec
