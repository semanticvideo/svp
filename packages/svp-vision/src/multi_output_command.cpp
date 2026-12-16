#include "multi_output_command.hpp"

#include <stdexcept>

#if defined(_WIN32)

namespace svp::vision::detail {

MultiOutputCommand::MultiOutputCommand(const std::string&, std::size_t) {
  throw std::runtime_error("a command with several outputs is not available on this system");
}
MultiOutputCommand::~MultiOutputCommand() = default;
std::size_t MultiOutputCommand::read(std::size_t, void*, std::size_t) { return 0; }
std::vector<std::string> MultiOutputCommand::read_all(const std::vector<std::size_t>&) {
  return {};
}
void MultiOutputCommand::close(std::size_t) {}
void MultiOutputCommand::stop() {}
int MultiOutputCommand::wait() { return -1; }

}  // namespace svp::vision::detail

#else

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace svp::vision::detail {
namespace {

// Pipe ends are moved to this number or above, so none of them is a
// descriptor the command itself uses.
constexpr int kFirstPrivateDescriptor = 10;

[[noreturn]] void throw_os(const char* what, int error) {
  throw std::runtime_error(std::string(what) + ": " + std::strerror(error));
}

void close_descriptor(int& descriptor) {
  if (descriptor >= 0) ::close(descriptor);
  descriptor = -1;
}

// A pipe no other child of this process inherits.
struct Pipe {
  int read = -1;
  int write = -1;

  Pipe() {
    int ends[2] = {-1, -1};
    if (::pipe(ends) != 0) throw_os("cannot create a pipe", errno);
    read = ::fcntl(ends[0], F_DUPFD_CLOEXEC, kFirstPrivateDescriptor);
    write = ::fcntl(ends[1], F_DUPFD_CLOEXEC, kFirstPrivateDescriptor);
    const int error = errno;
    ::close(ends[0]);
    ::close(ends[1]);
    if (read < 0 || write < 0) {
      close_descriptor(read);
      close_descriptor(write);
      throw_os("cannot create a pipe", error);
    }
  }
  ~Pipe() {
    close_descriptor(read);
    close_descriptor(write);
  }
  Pipe(const Pipe&) = delete;
  Pipe& operator=(const Pipe&) = delete;

  int release_read() {
    const int descriptor = read;
    read = -1;
    return descriptor;
  }
};

void check_setup(int status) {
  if (status != 0) throw_os("cannot prepare a command", status);
}

struct SpawnSetup {
  posix_spawn_file_actions_t actions{};
  posix_spawnattr_t attributes{};

  SpawnSetup() {
    check_setup(posix_spawn_file_actions_init(&actions));
    if (const int status = posix_spawnattr_init(&attributes); status != 0) {
      posix_spawn_file_actions_destroy(&actions);
      check_setup(status);
    }
  }
  ~SpawnSetup() {
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
  }
  SpawnSetup(const SpawnSetup&) = delete;
  SpawnSetup& operator=(const SpawnSetup&) = delete;
};

// Bytes read at a time when the length of an output is not known.
constexpr std::size_t kReadAllChunk = 65536;

// What a shell reports for a command a signal ended.
constexpr int kSignalExitBase = 128;

std::size_t read_fully(int descriptor, void* bytes, std::size_t size) {
  if (descriptor < 0) return 0;
  auto* next = static_cast<std::byte*>(bytes);
  std::size_t total = 0;
  while (total < size) {
    const ssize_t count = ::read(descriptor, next + total, size - total);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) break;
    total += static_cast<std::size_t>(count);
  }
  return total;
}

}  // namespace

MultiOutputCommand::MultiOutputCommand(const std::string& command, std::size_t outputs) {
  if (outputs == 0 || output_descriptor(outputs - 1) >= kFirstPrivateDescriptor) {
    throw std::invalid_argument("a command has too many outputs, or none");
  }
  // No allocation may fail once the command runs.
  descriptors_.reserve(outputs);
  std::vector<Pipe> pipes(outputs);
  SpawnSetup setup;
  check_setup(posix_spawn_file_actions_addopen(&setup.actions, STDIN_FILENO, "/dev/null",
                                               O_RDONLY, 0));
  for (std::size_t output = 0; output < outputs; ++output) {
    check_setup(posix_spawn_file_actions_adddup2(&setup.actions, pipes[output].write,
                                                 output_descriptor(output)));
  }
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
  // Apple: the command gets only the descriptors named here.
  check_setup(posix_spawn_file_actions_addinherit_np(&setup.actions, STDERR_FILENO));
  check_setup(posix_spawnattr_setflags(&setup.attributes, POSIX_SPAWN_CLOEXEC_DEFAULT));
#endif
  std::string shell = "/bin/sh";
  std::string option = "-c";
  std::string script = "exec " + command;
  const std::array<char*, 4> arguments{shell.data(), option.data(), script.data(), nullptr};
  pid_t pid = -1;
  const int status = ::posix_spawn(&pid, shell.c_str(), &setup.actions, &setup.attributes,
                                   arguments.data(), environ);
  if (status != 0) throw_os("cannot start a command", status);
  pid_ = pid;
  for (Pipe& pipe : pipes) descriptors_.push_back(pipe.release_read());
}

MultiOutputCommand::~MultiOutputCommand() {
  if (pid_ > 0) {
    stop();
    (void)wait();
  }
}

std::size_t MultiOutputCommand::read(std::size_t output, void* bytes, std::size_t size) {
  return read_fully(descriptors_.at(output), bytes, size);
}

std::vector<std::string> MultiOutputCommand::read_all(const std::vector<std::size_t>& outputs) {
  std::vector<std::string> texts(outputs.size());
  std::vector<pollfd> open;
  for (const std::size_t output : outputs) {
    // poll skips a descriptor that is closed, which is -1.
    open.push_back({.fd = descriptors_.at(output), .events = POLLIN, .revents = 0});
  }
  std::vector<char> chunk(kReadAllChunk);
  const auto left = [&open] {
    return std::any_of(open.begin(), open.end(), [](const pollfd& entry) { return entry.fd >= 0; });
  };
  while (left()) {
    if (::poll(open.data(), static_cast<nfds_t>(open.size()), -1) < 0) {
      if (errno == EINTR) continue;
      throw_os("cannot wait for a command's output", errno);
    }
    for (std::size_t index = 0; index < open.size(); ++index) {
      if (open[index].fd < 0 || open[index].revents == 0) continue;
      const ssize_t count = ::read(open[index].fd, chunk.data(), chunk.size());
      if (count > 0) {
        texts[index].append(chunk.data(), static_cast<std::size_t>(count));
      } else if (count == 0 || errno != EINTR) {
        open[index].fd = -1;
      }
    }
  }
  return texts;
}

void MultiOutputCommand::close(std::size_t output) { close_descriptor(descriptors_.at(output)); }

void MultiOutputCommand::stop() {
  if (pid_ > 0) ::kill(pid_, SIGKILL);
}

int MultiOutputCommand::wait() {
  for (int& descriptor : descriptors_) close_descriptor(descriptor);
  int status = 0;
  while (::waitpid(pid_, &status, 0) < 0) {
    if (errno != EINTR) {
      pid_ = -1;
      return -1;
    }
  }
  pid_ = -1;
  return WIFEXITED(status) ? WEXITSTATUS(status) : kSignalExitBase + WTERMSIG(status);
}

}  // namespace svp::vision::detail

#endif
