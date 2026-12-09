// Calibration scratch folders and the process's exit cleanup registry
// (svp/exec/exit_cleanup.hpp). Every calibration folder in $TMPDIR (the clip
// folder CalibrationClipFile writes on first use and each calibration's
// cache and scratch folders) is a CalibrationTemporaryDirectory
// (workers/capacity_record_support.hpp): registered while its owner holds it,
// so a process that ends first (a forced stop) still removes it, and no
// longer registered once the owner has removed it.

#include "workers/capacity_record_support.hpp"

#include "svp/exec/exit_cleanup.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

namespace fs = std::filesystem;
using svp::builder::workers::CalibrationTemporaryDirectory;

void require(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "requirement failed: " << what << "\n";
    std::exit(1);
  }
}

void test_calibration_directory_is_removed_by_exit_cleanup() {
  fs::path held;
  {
    const CalibrationTemporaryDirectory directory("svp-calibration-scratch-test");
    held = directory.path();
    require(fs::is_directory(held), "the directory exists while its owner holds it");
    (void)svp::exec::remove_registered_exit_cleanup();
    require(!fs::exists(held), "exit cleanup removes a held calibration directory");
  }
  fs::path released;
  {
    const CalibrationTemporaryDirectory directory("svp-calibration-scratch-test");
    released = directory.path();
  }
  require(!fs::exists(released), "the owner removes its directory");
  fs::create_directories(released);
  (void)svp::exec::remove_registered_exit_cleanup();
  require(fs::exists(released), "a removed directory is no longer registered");
  fs::remove_all(released);
}

}  // namespace

int main() {
  test_calibration_directory_is_removed_by_exit_cleanup();
  std::cout << "All calibration scratch tests passed.\n";
  return 0;
}
