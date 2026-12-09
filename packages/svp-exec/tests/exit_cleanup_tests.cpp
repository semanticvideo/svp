// Exit cleanup registry (exit_cleanup.hpp): what an early exit removes is
// exactly what owners registered and have not yet unregistered, files and
// directory trees alike, and each path is removed once.

#include "exec_test_support.hpp"
#include "svp/exec/exit_cleanup.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;
using svp::exec::test::expect;

fs::path make_root(const std::string& name) {
  const fs::path root = fs::temp_directory_path() /
                        ("svp-exit-cleanup-tests-" + std::to_string(::getpid()) + "-" + name);
  fs::remove_all(root);
  fs::create_directories(root);
  return root;
}

void test_registered_paths_are_removed() {
  const fs::path root = make_root("registered");
  const fs::path tree = root / "tree";
  fs::create_directories(tree / "nested");
  std::ofstream(tree / "nested" / "file") << "x";
  const fs::path file = root / "file";
  std::ofstream(file) << "x";
  svp::exec::register_exit_cleanup(tree);
  svp::exec::register_exit_cleanup(file);

  expect(svp::exec::remove_registered_exit_cleanup().empty(), "every registered path is removed");
  expect(!fs::exists(tree), "a registered directory tree is removed");
  expect(!fs::exists(file), "a registered file is removed");
  fs::remove_all(root);
}

void test_unregistered_paths_are_kept() {
  const fs::path root = make_root("unregistered");
  const fs::path owned = root / "owned";
  fs::create_directories(owned);
  svp::exec::register_exit_cleanup(owned);
  svp::exec::unregister_exit_cleanup(owned);

  expect(svp::exec::remove_registered_exit_cleanup().empty(), "nothing is left to remove");
  expect(fs::exists(owned), "a path its owner unregistered is left to the owner");
  fs::remove_all(root);
}

void test_cleanup_empties_the_registry() {
  const fs::path root = make_root("once");
  const fs::path first = root / "first";
  fs::create_directories(first);
  svp::exec::register_exit_cleanup(first);
  expect(svp::exec::remove_registered_exit_cleanup().empty(), "the first cleanup removes it");

  fs::create_directories(first);  // a later owner's path of the same name
  expect(svp::exec::remove_registered_exit_cleanup().empty(), "a second cleanup has nothing to do");
  expect(fs::exists(first), "a removed registration is not applied again");
  fs::remove_all(root);
}

}  // namespace

int main() {
  return svp::exec::test::run_tests(
      "svp-exec-exit-cleanup-tests",
      {
          {"registered paths are removed", test_registered_paths_are_removed},
          {"unregistered paths are kept", test_unregistered_paths_are_kept},
          {"cleanup empties the registry", test_cleanup_empties_the_registry},
      });
}
