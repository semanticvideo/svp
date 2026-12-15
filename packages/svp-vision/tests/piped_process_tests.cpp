// A child process fed and read at the same time.

#include "piped_process.hpp"

#include <atomic>
#include <cstdint>
#include <exception>
#include <fcntl.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using svp::vision::run_piped_process;
using Bytes = std::vector<std::uint8_t>;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

// Far more than any pipe or socket holds.
Bytes many_bytes(std::uint8_t seed) {
  Bytes bytes(6'000'000);
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    bytes[index] = static_cast<std::uint8_t>(index * 31 + (index >> 12) + seed);
  }
  return bytes;
}

std::vector<std::span<const std::uint8_t>> pieces_of(const Bytes& bytes) {
  const std::span<const std::uint8_t> all(bytes);
  const std::size_t first = bytes.size() / 3;
  return {all.first(first), {}, all.subspan(first)};
}

int open_descriptors() {
  int open = 0;
  for (int fd = 0; fd < 256; ++fd) open += ::fcntl(fd, F_GETFD) != -1 ? 1 : 0;
  return open;
}

void large_data_goes_both_ways() {
  const Bytes sent = many_bytes(1);
  const auto result = run_piped_process("cat", {}, pieces_of(sent));
  require(result.exit_code == 0 && result.output == sent && result.errors.empty(),
          "cat returns what it was given");
}

void a_child_may_stop_reading() {
  const Bytes sent = many_bytes(2);
  const auto result = run_piped_process("/usr/bin/true", {}, pieces_of(sent));
  require(result.exit_code == 0 && result.output.empty(), "no signal and no error");
  const auto head = run_piped_process("head", {"-c", "10"}, pieces_of(sent));
  require(head.exit_code == 0 && head.output == Bytes(sent.begin(), sent.begin() + 10),
          "the output so far is kept");
}

void exit_codes_and_errors_are_reported() {
  require(run_piped_process("/usr/bin/false", {}, {}).exit_code == 1, "a failing program");
  const auto result = run_piped_process("/bin/sh", {"-c", "echo broken >&2; kill -9 $$"}, {});
  require(result.exit_code == 128 + 9 && result.errors == "broken\n", "a killed program");
  const auto noisy =
      run_piped_process("/bin/sh", {"-c", "head -c 300000 /dev/zero >&2; echo done"}, {});
  require(noisy.exit_code == 0 && noisy.output.size() == 5 && noisy.errors.size() < 300'000,
          "long complaints do not block the program");
}

void arguments_are_not_interpreted() {
  const std::string text = "$HOME `id` ; 'quoted'  *";
  const auto result = run_piped_process("/bin/echo", {text}, {});
  require(std::string(result.output.begin(), result.output.end()) == text + "\n", "no shell");
}

void a_missing_program_is_an_error() {
  const int before = open_descriptors();
  for (const char* program : {"/nonexistent/program", "no-such-program-in-path"}) {
    bool refused = false;
    try {
      (void)run_piped_process(program, {}, {});
    } catch (const std::runtime_error& error) {
      refused = std::string(error.what()).find(program) != std::string::npos;
    }
    require(refused, "the program is named");
  }
  require(open_descriptors() == before, "a failed start leaves nothing open");
}

void processes_do_not_hold_each_other_open() {
  const int before = open_descriptors();
  std::atomic<int> wrong{0};
  std::vector<std::thread> threads;
  for (std::uint8_t index = 0; index < 8; ++index) {
    threads.emplace_back([index, &wrong] {
      const Bytes sent = many_bytes(index);
      for (int round = 0; round < 3; ++round) {
        if (run_piped_process("cat", {}, pieces_of(sent)).output != sent) ++wrong;
      }
    });
  }
  for (std::thread& thread : threads) thread.join();
  require(wrong == 0, "every process returns its own data");
  require(open_descriptors() == before, "nothing stays open");
}

}  // namespace

int main() {
  try {
    large_data_goes_both_ways();
    a_child_may_stop_reading();
    exit_codes_and_errors_are_reported();
    arguments_are_not_interpreted();
    a_missing_program_is_an_error();
    processes_do_not_hold_each_other_open();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
