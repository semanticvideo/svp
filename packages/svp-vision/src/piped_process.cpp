#include "piped_process.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <stdexcept>
#include <string_view>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace svp::vision {
namespace {

constexpr std::size_t kReadBytes = 64 * 1024;
// Enough of a program's complaint to act on.
constexpr std::size_t kMaxErrorBytes = 4096;
// How long to wait for data before asking whether the process still runs.
// Only a descriptor copied into another process makes that question needed.
constexpr int kExitCheckMs = 200;
constexpr int kSignalExitBase = 128;

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif

[[noreturn]] void throw_os(std::string_view what, int error) {
  throw std::runtime_error(std::string(what) + ": " + std::strerror(error));
}

class Descriptor {
 public:
  Descriptor() = default;
  explicit Descriptor(int fd) : fd_(fd) {}
  Descriptor(Descriptor&& other) noexcept : fd_(other.fd_) { other.fd_ = -1; }
  Descriptor& operator=(Descriptor&& other) noexcept {
    std::swap(fd_, other.fd_);
    return *this;
  }
  ~Descriptor() { reset(); }

  [[nodiscard]] int get() const { return fd_; }
  [[nodiscard]] bool open() const { return fd_ >= 0; }
  void reset() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
  }

 private:
  int fd_ = -1;
};

struct Channel {
  Descriptor parent;
  Descriptor child;
};

// A socket pair rather than pipes: a socket can refuse SIGPIPE, and shutting
// down one direction ends the child's input even if another process happens to
// hold a copy of the descriptor.
Channel make_channel() {
  int fds[2] = {-1, -1};
#ifdef SOCK_CLOEXEC
  if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) != 0) {
    throw_os("socketpair failed", errno);
  }
#else
  if (::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) throw_os("socketpair failed", errno);
  for (const int fd : fds) ::fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
  Channel channel{Descriptor(fds[0]), Descriptor(fds[1])};
#ifdef SO_NOSIGPIPE
  const int enabled = 1;
  ::setsockopt(fds[0], SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled));
#endif
  if (::fcntl(fds[0], F_SETFL, O_NONBLOCK) != 0) throw_os("fcntl failed", errno);
  return channel;
}

class Child {
 public:
  Child(const std::filesystem::path& executable, const std::vector<std::string>& arguments,
        int io_fd, int error_fd);
  ~Child() {
    if (pid_ <= 0) return;
    ::kill(pid_, SIGKILL);
    (void)reap(0);
  }
  Child(const Child&) = delete;
  Child& operator=(const Child&) = delete;

  // Whether the process has ended, without waiting for it.
  [[nodiscard]] bool ended() { return pid_ <= 0 || reap(WNOHANG); }
  // Waits for the end and returns the exit code.
  [[nodiscard]] int wait() {
    if (pid_ > 0 && !reap(0)) throw std::runtime_error("the process's exit status is lost");
    return WIFEXITED(status_) ? WEXITSTATUS(status_) : kSignalExitBase + WTERMSIG(status_);
  }

 private:
  bool reap(int options) {
    pid_t reaped = -1;
    do {
      reaped = ::waitpid(pid_, &status_, options);
    } while (reaped < 0 && errno == EINTR);
    if (reaped != pid_) return false;
    pid_ = -1;
    return true;
  }

  pid_t pid_ = -1;
  int status_ = 0;
};

struct SpawnSetup {
  posix_spawn_file_actions_t actions{};
  posix_spawnattr_t attributes{};

  SpawnSetup() {
    posix_spawn_file_actions_init(&actions);
    posix_spawnattr_init(&attributes);
  }
  ~SpawnSetup() {
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
  }
  SpawnSetup(const SpawnSetup&) = delete;
  SpawnSetup& operator=(const SpawnSetup&) = delete;
};

Child::Child(const std::filesystem::path& executable, const std::vector<std::string>& arguments,
             int io_fd, int error_fd) {
  SpawnSetup setup;
  posix_spawn_file_actions_adddup2(&setup.actions, io_fd, STDIN_FILENO);
  posix_spawn_file_actions_adddup2(&setup.actions, io_fd, STDOUT_FILENO);
  posix_spawn_file_actions_adddup2(&setup.actions, error_fd, STDERR_FILENO);
  // The child starts with ordinary signals, whatever this thread blocks.
  sigset_t none;
  sigemptyset(&none);
  sigset_t defaults;
  sigemptyset(&defaults);
  sigaddset(&defaults, SIGPIPE);
  posix_spawnattr_setsigmask(&setup.attributes, &none);
  posix_spawnattr_setsigdefault(&setup.attributes, &defaults);
  short flags = POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF;
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
  // Apple: the child gets the three descriptors above and no other, not even
  // one that another thread has only just opened.
  flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
#endif
  posix_spawnattr_setflags(&setup.attributes, flags);

  std::vector<std::string> storage{executable.string()};
  storage.insert(storage.end(), arguments.begin(), arguments.end());
  std::vector<char*> argv;
  for (std::string& argument : storage) argv.push_back(argument.data());
  argv.push_back(nullptr);
  const int error = ::posix_spawnp(&pid_, argv.front(), &setup.actions, &setup.attributes,
                                   argv.data(), environ);
  if (error != 0) {
    pid_ = -1;
    throw_os("cannot start " + executable.string(), error);
  }
}

class InputFeed {
 public:
  InputFeed(int fd, std::span<const std::span<const std::uint8_t>> pieces)
      : fd_(fd), pieces_(pieces) {}

  [[nodiscard]] bool done() const { return done_; }

  // Sends until the socket is full, then ends the input after the last piece.
  void send_some() {
    while (!done_) {
      if (piece_ == pieces_.size()) return finish();
      const auto rest = pieces_[piece_].subspan(sent_);
      if (rest.empty()) {
        ++piece_;
        sent_ = 0;
        continue;
      }
      const ssize_t sent = ::send(fd_, rest.data(), rest.size(), kSendFlags);
      if (sent >= 0) {
        sent_ += static_cast<std::size_t>(sent);
      } else if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOBUFS) {
        return;
      } else if (errno == EPIPE || errno == ECONNRESET) {
        done_ = true;  // The child stopped reading; its exit code says why.
      } else if (errno != EINTR) {
        throw_os("cannot send to the process", errno);
      }
    }
  }

 private:
  void finish() {
    ::shutdown(fd_, SHUT_WR);
    done_ = true;
  }

  int fd_;
  std::span<const std::span<const std::uint8_t>> pieces_;
  std::size_t piece_ = 0;
  std::size_t sent_ = 0;
  bool done_ = false;
};

// Hands everything that has arrived to `take`; false at the end of the data.
template <typename Take>
bool receive(int fd, const Take& take) {
  std::array<std::uint8_t, kReadBytes> buffer;
  while (true) {
    const ssize_t count = ::recv(fd, buffer.data(), buffer.size(), 0);
    if (count > 0) {
      take(std::span<const std::uint8_t>(buffer.data(), static_cast<std::size_t>(count)));
    } else if (count == 0 || errno == ECONNRESET) {
      return false;
    } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
      return true;
    } else if (errno != EINTR) {
      throw_os("cannot read from the process", errno);
    }
  }
}

}  // namespace

PipedProcessResult run_piped_process(const std::filesystem::path& executable,
                                     const std::vector<std::string>& arguments,
                                     std::span<const std::span<const std::uint8_t>> input) {
  Channel io = make_channel();
  Channel errors = make_channel();
  Child child(executable, arguments, io.child.get(), errors.child.get());
  io.child.reset();
  errors.child.reset();

  PipedProcessResult result;
  InputFeed feed(io.parent.get(), input);
  const auto take_output = [&](std::span<const std::uint8_t> bytes) {
    result.output.insert(result.output.end(), bytes.begin(), bytes.end());
  };
  const auto take_errors = [&](std::span<const std::uint8_t> bytes) {
    const std::size_t room = kMaxErrorBytes - result.errors.size();
    const auto kept = bytes.first(std::min(room, bytes.size()));
    result.errors.append(kept.begin(), kept.end());
  };
  while (io.parent.open() || errors.parent.open()) {
    // poll() skips a closed descriptor, which is negative.
    std::array<pollfd, 2> waits{
        pollfd{.fd = io.parent.get(),
               .events = static_cast<short>(feed.done() ? POLLIN : POLLIN | POLLOUT),
               .revents = 0},
        pollfd{.fd = errors.parent.get(), .events = POLLIN, .revents = 0}};
    const int ready = ::poll(waits.data(), waits.size(), kExitCheckMs);
    if (ready < 0 && errno != EINTR) throw_os("poll failed", errno);
    // After the end of the process nothing more can arrive.
    const bool last = ready == 0 && child.ended();
    if (io.parent.open()) {
      if (!feed.done()) feed.send_some();
      if (!receive(io.parent.get(), take_output) || last) io.parent.reset();
    }
    if (errors.parent.open() && (!receive(errors.parent.get(), take_errors) || last)) {
      errors.parent.reset();
    }
  }
  result.exit_code = child.wait();
  return result;
}

}  // namespace svp::vision
