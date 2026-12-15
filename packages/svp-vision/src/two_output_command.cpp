#include "two_output_command.hpp"

#include <cstddef>
#include <stdexcept>

#if defined(_WIN32)

namespace svp::vision::detail {

TwoOutputCommand::TwoOutputCommand(const std::string&) {
  throw std::runtime_error("a command with two outputs is not available on this system");
}
TwoOutputCommand::~TwoOutputCommand() = default;
bool TwoOutputCommand::read_first(void*, std::size_t) { return false; }
bool TwoOutputCommand::read_second(void*, std::size_t) { return false; }
void TwoOutputCommand::close_second() {}
void TwoOutputCommand::stop() {}
bool TwoOutputCommand::wait() { return false; }

}  // namespace svp::vision::detail

#else

#include <array>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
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

bool read_fully(int descriptor, void* bytes, std::size_t size) {
  if (descriptor < 0) return false;
  auto* next = static_cast<std::byte*>(bytes);
  while (size > 0) {
    const ssize_t count = ::read(descriptor, next, size);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) return false;
    next += count;
    size -= static_cast<std::size_t>(count);
  }
  return true;
}

}  // namespace

TwoOutputCommand::TwoOutputCommand(const std::string& command) {
  Pipe first;
  Pipe second;
  SpawnSetup setup;
  posix_spawn_file_actions_addopen(&setup.actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_adddup2(&setup.actions, first.write, STDOUT_FILENO);
  posix_spawn_file_actions_adddup2(&setup.actions, second.write, kSecondOutputDescriptor);
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
  // Apple: the command gets only the descriptors named here.
  posix_spawn_file_actions_addinherit_np(&setup.actions, STDERR_FILENO);
  posix_spawnattr_setflags(&setup.attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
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
  first_ = first.release_read();
  second_ = second.release_read();
}

TwoOutputCommand::~TwoOutputCommand() {
  if (pid_ > 0) {
    stop();
    (void)wait();
  }
}

bool TwoOutputCommand::read_first(void* bytes, std::size_t size) {
  return read_fully(first_, bytes, size);
}

bool TwoOutputCommand::read_second(void* bytes, std::size_t size) {
  return read_fully(second_, bytes, size);
}

void TwoOutputCommand::close_second() { close_descriptor(second_); }

void TwoOutputCommand::stop() {
  if (pid_ > 0) ::kill(pid_, SIGKILL);
}

bool TwoOutputCommand::wait() {
  close_descriptor(first_);
  close_descriptor(second_);
  int status = 0;
  while (::waitpid(pid_, &status, 0) < 0) {
    if (errno != EINTR) {
      pid_ = -1;
      return false;
    }
  }
  pid_ = -1;
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

}  // namespace svp::vision::detail

#endif
