#include "svp/progress/measurement_file.hpp"
#include "svp/progress/measurement_queue.hpp"

#include <array>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <memory>
#include <string>

#include <unistd.h>

namespace {

namespace fs = std::filesystem;
using svp::progress::MeasurementFile;
using svp::progress::MeasurementQueue;

void set_capture_directory(const fs::path& directory) {
  assert(::setenv("SVP_MEASURE_DIR", directory.c_str(), 1) == 0);
}

void rejects_shared_directory_and_symlink(const fs::path& root) {
  fs::permissions(root, fs::perms::group_read, fs::perm_options::add);
  set_capture_directory(root);
  MeasurementFile shared;
  assert(!shared.open());
  fs::permissions(root, fs::perms::group_read, fs::perm_options::remove);

  const auto link = root / "link";
  fs::create_directory_symlink(root, link);
  set_capture_directory(link.string() + "/");
  MeasurementFile symlink;
  assert(!symlink.open());
  fs::remove(link);
}

void writes_private_files_within_the_process_budget(const fs::path& root) {
  set_capture_directory(root);
  const std::array<std::byte, 8> bytes{};
  fs::path complete;
  {
    MeasurementFile capture;
    assert(capture.open());
    complete = root / capture.name();
    assert(capture.append(bytes));
    assert(!fs::exists(complete));
    assert(capture.finish());
  }
  assert(fs::file_size(complete) == bytes.size());
  assert((fs::status(complete).permissions() & (fs::perms::group_all | fs::perms::others_all)) ==
         fs::perms::none);

  fs::path incomplete;
  {
    MeasurementFile capture;
    assert(capture.open());
    incomplete = root / capture.name();
    assert(capture.append(bytes));
    assert(!capture.append(bytes));
    assert(!capture.append(std::span(bytes).first(1)));
    assert(!capture.finish());
  }
  assert(!fs::exists(incomplete));
  assert(fs::exists(complete));
  MeasurementFile exhausted;
  assert(!exhausted.open());
}

void drops_queued_payloads_when_capture_is_abandoned() {
  auto release = std::make_shared<std::promise<void>>();
  auto started = std::make_shared<std::promise<void>>();
  auto closed = std::make_shared<std::promise<void>>();
  const auto can_write = release->get_future().share();
  {
    MeasurementQueue queue([closed] { closed->set_value(); });
    assert(queue.submit(1, [started, can_write] {
      started->set_value();
      can_write.wait();
      return true;
    }));
    started->get_future().wait();
    auto payload = std::make_shared<int>(42);
    const std::weak_ptr<int> pending(payload);
    assert(queue.submit(1, [payload] { return *payload == 42; }));
    payload.reset();
    queue.abandon();
    assert(pending.expired());
    assert(!queue.available());
  }
  release->set_value();
  closed->get_future().wait();
}

}  // namespace

int main() {
  std::string directory = (fs::current_path() / "svp-measurement-test-XXXXXX").string();
  assert(::mkdtemp(directory.data()) != nullptr);
  rejects_shared_directory_and_symlink(directory);
  writes_private_files_within_the_process_budget(directory);
  drops_queued_payloads_when_capture_is_abandoned();
  fs::remove_all(directory);
}
