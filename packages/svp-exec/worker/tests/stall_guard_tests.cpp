// StallGuard (stall_guard.hpp): a read or write that waits past the limit
// cuts the connection and fails; time between calls, and a paused wait, are
// not counted.

#include "svp/exec/worker/stall_guard.hpp"
#include "worker_test_support.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <thread>

namespace {

using namespace svp::exec;
using namespace svp::exec::worker;
using namespace svp::exec::worker::test;

constexpr std::chrono::milliseconds kLimit{500};

Frame small_frame() {
  return Frame{.type = MessageType::error, .body = nlohmann::json::object(), .payloads = {}};
}

void test_a_silent_peer_is_cut_off() {
  FrameChannel channel;
  std::atomic<int> cuts{0};
  StallGuard stall(kLimit, [&] { ++cuts; ::shutdown(channel.fds[0], SHUT_RDWR); }, "the peer");
  expect_worker_error(WorkerErrorCode::io, [&] { (void)stall.read(*channel.left_reader); },
                      "a read that waits past the limit fails");
  expect(stall.stalled() && cuts == 1, "the connection was cut once");
  expect_worker_error(WorkerErrorCode::io, [&] { (void)stall.read(*channel.left_reader); },
                      "and nothing more is read");
}

void test_a_peer_that_stops_reading_is_cut_off() {
  FrameChannel channel;
  StallGuard stall(kLimit, [&] { ::shutdown(channel.fds[0], SHUT_RDWR); }, "the peer");
  // The other end reads nothing, so the writes fill the socket and block.
  const std::vector<std::byte> payload(64 * 1024);
  expect_worker_error(WorkerErrorCode::io,
                      [&] {
                        while (true) {
                          stall.write(*channel.left_writer,
                                      Frame{.type = MessageType::error,
                                            .body = nlohmann::json::object(),
                                            .payloads = {payload}});
                        }
                      },
                      "a write that waits past the limit fails");
  expect(stall.stalled(), "the connection was cut");
}

void test_time_between_calls_is_not_counted() {
  FrameChannel channel;
  StallGuard stall(kLimit, [&] { ::shutdown(channel.fds[0], SHUT_RDWR); }, "the peer");
  channel.right_writer->write(small_frame());
  channel.right_writer->write(small_frame());
  expect(stall.read(*channel.left_reader).has_value(), "the first frame is read");
  std::this_thread::sleep_for(2 * kLimit);
  expect(stall.read(*channel.left_reader).has_value(), "the second, after a long pause");
  std::thread late([&] {
    std::this_thread::sleep_for(kLimit / 5);
    channel.right_writer->write(small_frame());
  });
  expect(stall.read(*channel.left_reader).has_value(), "a frame within the limit is read");
  late.join();
  expect(!stall.stalled(), "and nothing was cut");
}

void test_a_paused_wait_is_not_counted() {
  FrameChannel channel;
  StallGuard stall(kLimit, [&] { ::shutdown(channel.fds[0], SHUT_RDWR); }, "the peer");
  std::thread late([&] {
    std::this_thread::sleep_for(3 * kLimit);
    channel.right_writer->write(small_frame());
  });
  {
    const StallGuard::Pause pause(stall);
    expect(stall.read(*channel.left_reader).has_value(), "a paused read waits for the peer");
  }
  late.join();
  expect(!stall.stalled(), "and is not cut");
}

}  // namespace

int main() {
  std::signal(SIGPIPE, SIG_IGN);
  return svp::exec::test::run_tests(
      "svp-exec-worker-stall-guard-tests",
      {
          {"a silent peer is cut off", test_a_silent_peer_is_cut_off},
          {"a peer that stops reading is cut off", test_a_peer_that_stops_reading_is_cut_off},
          {"time between calls is not counted", test_time_between_calls_is_not_counted},
          {"a paused wait is not counted", test_a_paused_wait_is_not_counted},
      });
}
