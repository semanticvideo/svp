// Listing and capturing the shared staging directory while another stage
// creates, renames and removes files and directories in it: the walk skips
// what is gone, misses nothing that stays, and still fails on any other
// error; a file that goes inside the captured scope is an error.

#include "engine/staging_scope.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

namespace {

namespace fs = std::filesystem;
using namespace svp::builder::engine;

// Walks made while the other stage writes: a walk that does not tolerate
// changes fails within the first few.
constexpr int kWalks = 1000;
// Only a failing test waits this long.
constexpr auto kPatience = std::chrono::seconds(30);

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Test failed: " << message << "\n";
    std::exit(1);
  }
}

void write(const fs::path& path, const std::string& content) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << content;
}

struct Staging {
  fs::path root = fs::temp_directory_path() /
                  ("svp-staging-scope-tests-" + std::to_string(::getpid()));
  Staging() { fs::remove_all(root); }
  ~Staging() { fs::remove_all(root); }
};

// Another stage at work: over and over it writes a temporary file and renames
// it into place, then removes it, and makes and removes a directory.
class OtherStage {
 public:
  explicit OtherStage(const fs::path& directory)
      : thread_([this, directory] {
          while (!stop_) {
            write(directory / "records.jsonl.tmp", "{}\n");
            fs::rename(directory / "records.jsonl.tmp", directory / "records.jsonl");
            write(directory / "passing" / "deeper" / "part.bin", "x");
            fs::remove_all(directory / "passing");
            fs::remove(directory / "records.jsonl");
          }
        }) {}
  ~OtherStage() {
    stop_ = true;
    thread_.join();
  }

 private:
  std::atomic<bool> stop_{false};
  std::thread thread_;
};

// What stays, on both sides of the changing files in name order and below
// them.
std::vector<std::string> write_stable_entries(const fs::path& root) {
  std::vector<std::string> entries{"colors/", "shared/", "shared/deep/", "text/"};
  for (int index = 0; index < 20; ++index) {
    for (const std::string directory : {"colors/", "shared/", "shared/deep/", "text/"}) {
      entries.push_back(directory + std::to_string(index) + ".bin");
      write(root / entries.back(), "kept");
    }
  }
  return entries;
}

void test_walk_beside_a_writing_stage() {
  const Staging staging;
  const std::vector<std::string> stable = write_stable_entries(staging.root);
  const OtherStage other(staging.root / "shared");
  for (int walk = 0; walk < kWalks; ++walk) {
    std::vector<std::string> listed;
    try {
      listed = list_staging_entries(staging.root);
    } catch (const std::exception& error) {
      require(false, "walk " + std::to_string(walk) + " failed: " + error.what());
    }
    for (const std::string& entry : stable) {
      require(std::binary_search(listed.begin(), listed.end(), entry),
              "walk " + std::to_string(walk) + " missed " + entry);
    }
    const auto captured = capture_staging_scope(staging.root, {{"colors/"}});
    require(captured.size() == 21, "a capture beside the other stage holds its whole scope");
  }
}

void test_file_gone_from_the_captured_scope() {
  const Staging staging;
  write_stable_entries(staging.root);
  const OtherStage other(staging.root / "shared");
  const auto deadline = std::chrono::steady_clock::now() + kPatience;
  std::string failure;
  while (failure.empty() && std::chrono::steady_clock::now() < deadline) {
    try {
      (void)capture_staging_scope(staging.root, {{"shared/"}});
    } catch (const std::runtime_error& error) {
      failure = error.what();
    }
  }
  require(failure.starts_with("cannot read staging file: ") &&
              failure.find("shared") != std::string::npos,
          "a listed file that is gone when its bytes are read fails the capture: " + failure);
}

void test_other_errors_fail_with_the_path() {
  const Staging staging;
  write(staging.root / "colors" / "kept.bin", "kept");
  fs::permissions(staging.root / "colors", fs::perms::none);
  std::string failure;
  try {
    (void)list_staging_entries(staging.root);
  } catch (const std::exception& error) {
    failure = error.what();
  }
  fs::permissions(staging.root / "colors", fs::perms::owner_all);
  require(failure.find((staging.root / "colors").string()) != std::string::npos,
          "a directory that cannot be read fails the walk, naming it");
}

void test_paths_and_missing_staging() {
  const Staging staging;
  require(list_staging_entries(staging.root).empty(), "no staging directory has no entries");
  write(staging.root / "a" / "b.bin", "kept");
  fs::create_directory_symlink(staging.root / "a", staging.root / "link");
  const std::vector<std::string> expected{"a/", "a/b.bin", "link/"};
  require(list_staging_entries(staging.root) == expected &&
              list_staging_entries(staging.root / "") == expected,
          "entries are named by where they are in staging, and links are not followed");
}

}  // namespace

int main(int argc, char** argv) {
  // One test by name, or all of them.
  const std::string only = argc > 1 ? argv[1] : "";
  if (only.empty() || only == "walk") test_walk_beside_a_writing_stage();
  if (only.empty() || only == "gone") test_file_gone_from_the_captured_scope();
  if (only.empty() || only == "errors") test_other_errors_fail_with_the_path();
  if (only.empty() || only == "paths") test_paths_and_missing_staging();
  std::cout << "staging scope tests passed\n";
  return 0;
}
