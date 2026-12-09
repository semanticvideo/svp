#include "embedded_svpi_test_declarations.hpp"
#include "embedded_svpi_test_support.hpp"

#include "svp/package/embedded_svpi.hpp"

#include <filesystem>
#include <fstream>
#include <set>
#include <string>

#include <sys/stat.h>

namespace {

using namespace svp::package;
using namespace svp::package::test;

namespace fs = std::filesystem;

fs::perms mode_of(const fs::path& path) {
  return fs::status(path).permissions();
}

// The mode the .svp and .svpi outputs get: a file std::ofstream creates.
fs::perms ordinary_created_mode(const fs::path& directory) {
  const auto reference = directory / "ofstream-reference";
  { std::ofstream create(reference, std::ios::binary); }
  const auto mode = mode_of(reference);
  fs::remove(reference);
  return mode;
}

std::set<std::string> entries(const fs::path& directory) {
  std::set<std::string> names;
  for (const auto& entry : fs::directory_iterator(directory)) {
    names.insert(entry.path().filename().string());
  }
  return names;
}

// Published embedded and stripped outputs get the mode an ordinary new file
// gets under the process umask, and the mode probe leaves nothing behind.
void check_outputs_follow_umask(mode_t mask) {
  const mode_t previous = ::umask(mask);
  TempDirectory root;
  const auto original = root.path / "original.mp4";
  const auto svpi = root.path / "package.svpi";
  const auto embedded = root.path / "embedded.mp4";
  const auto stripped = root.path / "stripped.mp4";
  write_test_iso_bmff(original, true);
  write_bytes(svpi, {'P', 'K', 3, 4, 0, 1, 2, 3});

  const bool embedded_ok = embed_svpi_in_iso_bmff(original, svpi, embedded).success;
  const bool stripped_ok = strip_embedded_svpi(embedded, stripped).success;
  const auto expected = ordinary_created_mode(root.path);
  const auto names = entries(root.path);
  ::umask(previous);

  CHECK_EMBEDDED(embedded_ok);
  CHECK_EMBEDDED(stripped_ok);
  CHECK_EMBEDDED(mode_of(embedded) == expected);
  CHECK_EMBEDDED(mode_of(stripped) == expected);
  CHECK_EMBEDDED((names == std::set<std::string>{
      "original.mp4", "package.svpi", "embedded.mp4", "stripped.mp4"}));
}

void test_published_outputs_take_the_ordinary_created_file_mode() {
  const mode_t current = ::umask(0);
  ::umask(current);
  check_outputs_follow_umask(current);
  // A different umask must change the published mode the same way it changes
  // an ordinary file's, so the mode follows the policy rather than a constant.
  check_outputs_follow_umask(current ^ (S_IRWXG | S_IRWXO));
}

}  // namespace

void run_embedded_output_mode_tests() {
  test_published_outputs_take_the_ordinary_created_file_mode();
}
