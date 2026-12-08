// SignalWait (signal_wait.hpp): reports each signal sent, once, and never a
// stop and resume of the process, which macOS's sigwait takes for one, or,
// on macOS, a signal the process ignores.

#include "exec_test_support.hpp"
#include "svp/exec/signal_wait.hpp"

#include <chrono>
#include <csignal>
#include <optional>
#include <stdexcept>
#include <poll.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

using svp::exec::test::expect;

// How long the test waits for the waiter to report before it fails.
constexpr int kReportTimeoutMs = 10'000;

struct WaiterSetup {
  // Raise SIGUSR1 before the wait starts.
  bool pending_before_wait = false;
  // Ignore SIGINT (SIG_IGN), as a shell does for a background job.
  bool ignore_sigint = false;
};

// A child process that blocks SIGINT, SIGTERM, and SIGUSR1, and writes every
// signal its SignalWait reports to a pipe until SIGTERM.
class Waiter {
 public:
  explicit Waiter(WaiterSetup setup) {
    int fds[2];
    if (::pipe(fds) != 0) {
      throw std::runtime_error("pipe failed");
    }
    pid_ = ::fork();
    if (pid_ < 0) {
      // end() must never run with no child: kill(-1) signals every process.
      ::close(fds[0]);
      ::close(fds[1]);
      throw std::runtime_error("fork failed");
    }
    if (pid_ == 0) {
      ::close(fds[0]);
      sigset_t set;
      sigemptyset(&set);
      sigaddset(&set, SIGINT);
      sigaddset(&set, SIGTERM);
      sigaddset(&set, SIGUSR1);
      pthread_sigmask(SIG_BLOCK, &set, nullptr);
      // Set either way: a test run started in the background by a shell
      // without job control inherits SIGINT ignored.
      ::signal(SIGINT, setup.ignore_sigint ? SIG_IGN : SIG_DFL);
      if (setup.pending_before_wait) {
        ::raise(SIGUSR1);
      }
      svp::exec::SignalWait wait({SIGINT, SIGTERM, SIGUSR1});
      const int ready = 0;
      (void)::write(fds[1], &ready, sizeof(ready));
      while (true) {
        const int signal = wait.next();
        (void)::write(fds[1], &signal, sizeof(signal));
        if (signal == SIGTERM) {
          ::_exit(0);
        }
      }
    }
    ::close(fds[1]);
    reports_ = fds[0];
    if (next_report() != 0) {
      // The destructor does not run when the constructor throws.
      end();
      expect(false, "the waiter is ready");
    }
  }
  ~Waiter() { end(); }

  pid_t pid() const { return pid_; }

  // The next signal reported, or nullopt when none comes in time.
  std::optional<int> next_report() {
    pollfd ready{.fd = reports_, .events = POLLIN, .revents = 0};
    if (::poll(&ready, 1, kReportTimeoutMs) != 1) {
      return std::nullopt;
    }
    int signal = -1;
    if (::read(reports_, &signal, sizeof(signal)) != static_cast<ssize_t>(sizeof(signal))) {
      return std::nullopt;
    }
    return signal;
  }

  // Sends `signal` and returns what the waiter reports next.
  std::optional<int> send(int signal) {
    ::kill(pid_, signal);
    return next_report();
  }

 private:
  void end() {
    ::kill(pid_, SIGKILL);
    int status = 0;
    ::waitpid(pid_, &status, 0);
    ::close(reports_);
  }

  pid_t pid_ = -1;
  int reports_ = -1;
};

void test_each_signal_sent_is_reported_once() {
  Waiter waiter({});
  expect(waiter.send(SIGUSR1) == SIGUSR1, "SIGUSR1 is reported");
  expect(waiter.send(SIGINT) == SIGINT, "SIGINT is reported");
  expect(waiter.send(SIGUSR1) == SIGUSR1, "SIGUSR1 is reported again when sent again");
  expect(waiter.send(SIGTERM) == SIGTERM, "SIGTERM is reported");
}

void test_a_signal_pending_before_the_wait_is_reported() {
  Waiter waiter({.pending_before_wait = true});
  expect(waiter.next_report() == SIGUSR1, "the pending SIGUSR1 is reported");
  expect(waiter.send(SIGTERM) == SIGTERM, "and only once");
}

void test_a_stop_and_resume_is_not_a_signal() {
  Waiter waiter({});
  int status = 0;
  ::kill(waiter.pid(), SIGSTOP);
  expect(::waitpid(waiter.pid(), &status, WUNTRACED) == waiter.pid() && WIFSTOPPED(status),
         "the waiter stopped");
  ::kill(waiter.pid(), SIGCONT);
  expect(::waitpid(waiter.pid(), &status, WCONTINUED) == waiter.pid() && WIFCONTINUED(status),
         "the waiter resumed");
  // The first report after the resume is the signal sent next, not one the
  // resume made up.
  expect(waiter.send(SIGUSR1) == SIGUSR1, "the resume is not reported as a signal");
  expect(waiter.send(SIGTERM) == SIGTERM, "the waiter still takes signals");
}

#if defined(__APPLE__)
// macOS only: Linux's sigwait reports a blocked signal the process ignores,
// and SignalWait keeps that there.
void test_an_ignored_signal_is_not_reported() {
  Waiter waiter({.ignore_sigint = true});
  ::kill(waiter.pid(), SIGINT);
  expect(waiter.send(SIGUSR1) == SIGUSR1, "the ignored SIGINT is not reported");
  expect(waiter.send(SIGTERM) == SIGTERM, "the waiter still takes signals");
}
#endif

}  // namespace

int main() {
  return svp::exec::test::run_tests(
      "svp-exec-signal-wait-tests",
      {
          {"each signal sent is reported once", test_each_signal_sent_is_reported_once},
          {"a signal pending before the wait is reported",
           test_a_signal_pending_before_the_wait_is_reported},
          {"a stop and resume is not a signal", test_a_stop_and_resume_is_not_a_signal},
#if defined(__APPLE__)
          {"an ignored signal is not reported", test_an_ignored_signal_is_not_reported},
#endif
      });
}
