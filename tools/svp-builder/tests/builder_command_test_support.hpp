#pragma once

#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace svp::builder::test {

namespace fs = std::filesystem;

inline std::string read_file(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

struct CommandResult {
  int exit_code = -1;
  std::string out;
  std::string err;
};

// Runs the builder in the current working directory, capturing its output.
template <typename Check>
CommandResult run_builder(const fs::path& builder, const std::vector<std::string>& args,
                          const fs::path& capture_dir, Check check) {
  fs::create_directories(capture_dir);
  const fs::path out_path = capture_dir / "stdout.txt";
  const fs::path err_path = capture_dir / "stderr.txt";
  std::vector<std::string> storage{builder.string()};
  storage.insert(storage.end(), args.begin(), args.end());
  std::vector<char*> argv;
  for (auto& arg : storage) argv.push_back(arg.data());
  argv.push_back(nullptr);

  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, out_path.c_str(),
                                   O_WRONLY | O_CREAT | O_TRUNC, 0644);
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, err_path.c_str(),
                                   O_WRONLY | O_CREAT | O_TRUNC, 0644);
  pid_t pid = 0;
  const int spawn_error =
      posix_spawn(&pid, builder.c_str(), &actions, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  check(spawn_error == 0, "spawn the builder");
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0) {
    check(errno == EINTR, "wait for the builder");
  }
  return CommandResult{.exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1,
                       .out = read_file(out_path),
                       .err = read_file(err_path)};
}

}  // namespace svp::builder::test
