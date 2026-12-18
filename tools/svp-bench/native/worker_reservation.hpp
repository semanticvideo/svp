#pragma once

#include "durable_io.hpp"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <paths.h>
#include <pthread.h>
#include <spawn.h>
#include <stdexcept>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <system_error>
#include <thread>
#include <unistd.h>

extern char** environ;

namespace svp::bench {

// Use the system temporary directory shared by login sessions. The lock
// belongs to the open descriptor and the kernel releases it on process exit.
// Keep the inode in place so concurrent owners always lock the same file.
inline svp::exec::detail::UniqueFd reserve_worker() {
  constexpr char name[] = _PATH_TMP "svp-bench-worker.lock";
  const auto prior_umask = ::umask(0);
  const int raw = ::open(name, O_RDONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC,
                         S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
  const int error = errno;
  ::umask(prior_umask);
  if (raw < 0)
    throw std::system_error(error, std::generic_category(),
                            "open benchmark worker lock");
  svp::exec::detail::UniqueFd fd(raw);
  struct stat info{};
  if (::fstat(fd.get(), &info) != 0 || !S_ISREG(info.st_mode))
    throw std::runtime_error("benchmark worker lock is not a regular file");
  if (::flock(fd.get(), LOCK_EX | LOCK_NB) != 0) {
    if (errno == EWOULDBLOCK)
      throw std::runtime_error(
          "another benchmark holds the worker timing reservation");
    throw std::system_error(errno, std::generic_category(),
                            "reserve benchmark worker");
  }
  return fd;
}

inline void check_worker_call(int error, const char* action) {
  if (error) throw std::system_error(error, std::generic_category(), action);
}

// The supervisor starts one group. Set this while the cancellation signals
// are blocked, so the handler can safely forward them as soon as it is armed.
inline volatile sig_atomic_t worker_group = 0;

inline void stop_worker_group(int) {
  const int previous = errno;
  if (worker_group > 0) ::kill(-worker_group, SIGKILL);
  errno = previous;
}

inline int run_worker_session(char* program) {
  sigset_t signals, inherited;
  sigemptyset(&signals);
  for (int signal : {SIGHUP, SIGINT, SIGTERM}) sigaddset(&signals, signal);
  check_worker_call(::pthread_sigmask(SIG_BLOCK, &signals, &inherited), "block worker signals");
  const auto reservation = reserve_worker();
  struct sigaction action{};
  action.sa_handler = stop_worker_group;
  action.sa_mask = signals;
  for (int signal : {SIGHUP, SIGINT, SIGTERM}) {
    sigdelset(&inherited, signal);
    if (::sigaction(signal, &action, nullptr) < 0)
      check_worker_call(errno, "install worker signal handler");
  }

  // Put the helper and anything it starts in a separate group. This process
  // keeps the timing reservation and stays outside the group it may cancel.
  posix_spawnattr_t attributes;
  check_worker_call(::posix_spawnattr_init(&attributes), "initialize worker spawn");
  pid_t child = 0;
  try {
    check_worker_call(::posix_spawnattr_setflags(
        &attributes, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF),
        "configure worker spawn");
    check_worker_call(::posix_spawnattr_setpgroup(&attributes, 0), "set worker process group");
    check_worker_call(::posix_spawnattr_setsigmask(&attributes, &inherited), "set worker signal mask");
    check_worker_call(::posix_spawnattr_setsigdefault(&attributes, &signals), "reset worker signals");
    char* const arguments[]{program, nullptr};
    check_worker_call(::posix_spawn(&child, program, nullptr, &attributes, arguments, environ),
                      "start benchmark worker");
  } catch (...) {
    ::posix_spawnattr_destroy(&attributes);
    throw;
  }
  ::posix_spawnattr_destroy(&attributes);

  worker_group = child;
  check_worker_call(::pthread_sigmask(SIG_SETMASK, &inherited, nullptr), "unblock worker signals");
  int status = 0;
  pid_t exited;
  do {
    exited = ::waitpid(child, &status, 0);
  } while (exited < 0 && errno == EINTR);
  const int wait_error = exited < 0 ? errno : 0;
  // A decoder can outlive the direct child, including after a handler
  // failure. Wait for signal delivery and reaping before releasing the lock.
  constexpr auto kProcessExitPoll = std::chrono::milliseconds(10);
  ::kill(-child, SIGKILL);
  while (::kill(-child, 0) == 0) std::this_thread::sleep_for(kProcessExitPoll);
  worker_group = 0;
  check_worker_call(wait_error, "wait for benchmark worker");
  return WIFEXITED(status) ? WEXITSTATUS(status) : EXIT_FAILURE;
}

} // namespace svp::bench
