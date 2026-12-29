#include "float_pcm_decode.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace svp::audio {
namespace {

// A child that stops producing output must not block the build forever: any
// read that waits longer than this inactivity budget is treated as a hang.
// Generous enough for multi-hour sources on slow media.
constexpr int kSubprocessReadTimeoutMs = 300000;

void terminate_child(pid_t pid) {
  kill(pid, SIGKILL);
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
}

}  // namespace

void decode_float_pcm(const std::filesystem::path& ffmpeg_path,
                      const std::filesystem::path& audio_path,
                      std::int32_t channels,
                      std::string_view purpose,
                      const FloatPcmSink& sink) {
  if (channels <= 0) {
    throw std::invalid_argument("float PCM decode requires at least one channel");
  }
  const std::vector<std::string> arguments{
      ffmpeg_path.string(),
      "-v", "error",
      "-i", audio_path.string(),
      "-map", "0:a:0",
      "-f", "f32le",
      "-acodec", "pcm_f32le",
      "-",
  };
  const std::string label(purpose);

  int pipe_fds[2] = {-1, -1};
  if (pipe(pipe_fds) != 0) {
    throw std::runtime_error(std::string("pipe failed: ") + std::strerror(errno));
  }

  std::vector<char*> argv;
  argv.reserve(arguments.size() + 1);
  for (const std::string& argument : arguments) {
    argv.push_back(const_cast<char*>(argument.c_str()));
  }
  argv.push_back(nullptr);

  const pid_t pid = fork();
  if (pid < 0) {
    close(pipe_fds[0]);
    close(pipe_fds[1]);
    throw std::runtime_error(std::string("fork failed: ") + std::strerror(errno));
  }

  if (pid == 0) {
    close(pipe_fds[0]);
    dup2(pipe_fds[1], STDOUT_FILENO);
    const int devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) {
      dup2(devnull, STDERR_FILENO);
      close(devnull);
    }
    close(pipe_fds[1]);
    execvp(argv[0], argv.data());
    _exit(127);
  }

  close(pipe_fds[1]);
  const std::int64_t frame_bytes =
      static_cast<std::int64_t>(channels) * static_cast<std::int64_t>(sizeof(float));
  std::vector<char> carry;
  carry.reserve(static_cast<std::size_t>(frame_bytes));
  std::array<char, 65536> buffer{};
  while (true) {
    pollfd descriptor{};
    descriptor.fd = pipe_fds[0];
    descriptor.events = POLLIN;
    const int ready = poll(&descriptor, 1, kSubprocessReadTimeoutMs);
    if (ready < 0 && errno == EINTR) {
      continue;
    }
    if (ready == 0) {
      close(pipe_fds[0]);
      terminate_child(pid);
      throw std::runtime_error("ffmpeg " + label +
                               " decode produced no output before the read deadline");
    }
    if (ready < 0 || (descriptor.revents & (POLLERR | POLLNVAL)) != 0) {
      close(pipe_fds[0]);
      terminate_child(pid);
      throw std::runtime_error(
          std::string("poll on ffmpeg output failed: ") + std::strerror(errno));
    }
    const ssize_t count = read(pipe_fds[0], buffer.data(), buffer.size());
    if (count > 0) {
      // Bytes that split a float or a channel frame carry over to the next read.
      carry.insert(carry.end(), buffer.data(), buffer.data() + count);
      const std::int64_t complete =
          static_cast<std::int64_t>(carry.size()) / frame_bytes * frame_bytes;
      if (complete > 0) {
        const std::int64_t sample_count =
            complete / static_cast<std::int64_t>(sizeof(float));
        std::vector<float> samples(static_cast<std::size_t>(sample_count));
        std::memcpy(samples.data(), carry.data(),
                    static_cast<std::size_t>(complete));
        sink(samples.data(), complete / frame_bytes);
        carry.erase(carry.begin(), carry.begin() + complete);
      }
      continue;
    }
    if (count < 0 && errno == EINTR) {
      continue;
    }
    break;
  }
  close(pipe_fds[0]);

  int status = 0;
  pid_t waited = 0;
  do {
    waited = waitpid(pid, &status, 0);
  } while (waited < 0 && errno == EINTR);

  if (waited < 0) {
    throw std::runtime_error(std::string("waitpid failed: ") + std::strerror(errno));
  }
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    throw std::runtime_error("ffmpeg " + label + " decode failed with exit code " +
                             std::to_string(code));
  }
}

}  // namespace svp::audio
