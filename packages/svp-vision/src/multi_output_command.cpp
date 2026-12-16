#include "multi_output_command.hpp"

#include <stdexcept>

#if defined(_WIN32)

namespace svp::vision::detail {

MultiOutputCommand::MultiOutputCommand(const std::string&, std::size_t) {
  throw std::runtime_error("a command with several outputs is not available on this system");
}
MultiOutputCommand::~MultiOutputCommand() = default;
std::size_t MultiOutputCommand::read(std::size_t, void*, std::size_t) { return 0; }
std::string MultiOutputCommand::read_all(std::size_t) { return {}; }
void MultiOutputCommand::close(std::size_t) {}
void MultiOutputCommand::stop() {}
int MultiOutputCommand::wait() { return -1; }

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

// Bytes read at a time when the length of an output is not known.
constexpr std::size_t kReadAllChunk = 4096;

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
  std::vector<Pipe> pipes(outputs);
  SpawnSetup setup;
  posix_spawn_file_actions_addopen(&setup.actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
  for (std::size_t output = 0; output < outputs; ++output) {
    posix_spawn_file_actions_adddup2(&setup.actions, pipes[output].write,
                                     output_descriptor(output));
  }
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

std::string MultiOutputCommand::read_all(std::size_t output) {
  std::string text;
  std::array<char, kReadAllChunk> chunk{};
  while (const std::size_t count = read(output, chunk.data(), chunk.size())) {
    text.append(chunk.data(), count);
  }
  return text;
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
