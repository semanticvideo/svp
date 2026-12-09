// TemporaryFile (src/sqlite_index_access.hpp) and the process's exit cleanup
// registry: a live owner's path stays registered, a move hands the
// registration to the new owner, and a moved-from owner never removes or
// unregisters the path it gave away.

#include "sqlite_index_access.hpp"

#include "svp/exec/exit_cleanup.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <unistd.h>
#include <utility>

namespace {

namespace fs = std::filesystem;

void require(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "requirement failed: " << what << "\n";
    std::exit(1);
  }
}

fs::path touch(const fs::path& path) {
  std::ofstream(path, std::ios::binary) << "index";
  return path;
}

void test_move_construction_hands_over_the_registration(const fs::path& root) {
  const fs::path path = touch(root / "moved.sqlite");
  std::optional<svp::validation::TemporaryFile> owner;
  {
    svp::validation::TemporaryFile original(path);
    owner.emplace(std::move(original));
  }
  require(fs::exists(path), "the moved-from owner does not remove the path it gave away");
  (void)svp::exec::remove_registered_exit_cleanup();
  require(!fs::exists(path), "the path stays registered after its first owner is gone");
}

void test_move_assignment_releases_the_old_path(const fs::path& root) {
  const fs::path kept = touch(root / "kept.sqlite");
  const fs::path replaced = touch(root / "replaced.sqlite");
  svp::validation::TemporaryFile source(kept);
  svp::validation::TemporaryFile target(replaced);
  target = std::move(source);
  require(!fs::exists(replaced), "the assigned-to owner removes its old path");
  touch(replaced);
  (void)svp::exec::remove_registered_exit_cleanup();
  require(!fs::exists(kept), "the moved path stays registered");
  require(fs::exists(replaced), "the old path is no longer registered");
}

void test_owner_removes_and_unregisters(const fs::path& root) {
  const fs::path path = root / "owned.sqlite";
  { const svp::validation::TemporaryFile owner(touch(path)); }
  require(!fs::exists(path), "the owner removes its path");
  touch(path);
  (void)svp::exec::remove_registered_exit_cleanup();
  require(fs::exists(path), "a removed path is no longer registered");
}

}  // namespace

int main() {
  const fs::path root =
      fs::temp_directory_path() / ("svp-temporary-file-tests-" + std::to_string(::getpid()));
  fs::remove_all(root);
  fs::create_directories(root);
  test_move_construction_hands_over_the_registration(root);
  test_move_assignment_releases_the_old_path(root);
  test_owner_removes_and_unregisters(root);
  fs::remove_all(root);
  std::cout << "All temporary file tests passed.\n";
  return 0;
}
