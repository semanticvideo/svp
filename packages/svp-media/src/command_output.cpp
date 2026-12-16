#include "command_output.hpp"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <sys/wait.h>

namespace svp::media {

std::string shell_quote(const std::filesystem::path& path) {
  std::string quoted = "'";
  for (const char character : path.string()) {
    if (character == '\'') {
      quoted += "'\\''";
    } else {
      quoted += character;
    }
  }
  quoted += "'";
  return quoted;
}

std::string read_command_output(const std::string& command, std::string_view tool) {
  const std::string name(tool);
  FILE* pipe = popen(command.c_str(), "r");
  if (pipe == nullptr) {
    throw std::runtime_error("unable to run " + name);
  }

  std::string output;
  char buffer[4096];
  while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
    output += buffer;
  }

  const int status = pclose(pipe);
  if (status == -1) {
    throw std::runtime_error("unable to close " + name + " process");
  }
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    throw std::runtime_error(name + " failed with exit status " +
                             std::to_string(WIFEXITED(status) ? WEXITSTATUS(status)
                                                              : status));
  }
  return output;
}

}  // namespace svp::media
