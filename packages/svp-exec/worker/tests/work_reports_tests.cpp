// WORKING reports (work_reports.hpp, protocol 1.4): a worker at its own work
// on a put reports every interval and never after the work ended, and the
// coordinator times that work between reports: a worker that reports is
// kept however long it works, one that stops reporting is cut off, and an
// older worker's work stays untimed.

#include "svp/exec/worker/blob_source.hpp"
#include "svp/exec/worker/coordinator_session.hpp"
#include "svp/exec/worker/host_facts.hpp"
#include "svp/exec/worker/stall_guard.hpp"
#include "svp/exec/worker/transfer_messages.hpp"
#include "svp/exec/worker/work_reports.hpp"
#include "worker_test_support.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <functional>
#include <mutex>
#include <thread>

namespace {

using namespace svp::exec;
using namespace svp::exec::worker;
using namespace svp::exec::worker::test;

// The reports' interval here, and the coordinator's limit: ten reports fit
// in one limit, so a loaded machine never misses enough of them to be cut.
constexpr std::chrono::milliseconds kInterval{100};
constexpr std::chrono::milliseconds kLimit = 10 * kInterval;
// How long a test waits for a report it needs before it fails.
constexpr std::chrono::milliseconds kReportWait = 10 * kLimit;

// Polls `done` until it holds or `kReportWait` passed; whether it held.
bool eventually(const std::function<bool()>& done) {
  const auto give_up = std::chrono::steady_clock::now() + kReportWait;
  while (!done()) {
    if (std::chrono::steady_clock::now() >= give_up) {
      return false;
    }
    std::this_thread::sleep_for(kInterval / 10);
  }
  return true;
}

class RecordingWriter final : public FrameWriter {
 public:
  void write(const Frame& frame) override {
    const std::lock_guard lock(mutex_);
    types_.push_back(frame.type);
  }
  std::size_t count() {
    const std::lock_guard lock(mutex_);
    return types_.size();
  }
  bool all_working() {
    const std::lock_guard lock(mutex_);
    return std::all_of(types_.begin(), types_.end(),
                       [](MessageType type) { return type == MessageType::working; });
  }

 private:
  std::mutex mutex_;
  std::vector<MessageType> types_;
};

// Counts the frames it passes on to `out`.
class CountingWriter final : public FrameWriter {
 public:
  explicit CountingWriter(FrameWriter& out) : out_(out) {}
  void write(const Frame& frame) override {
    out_.write(frame);
    ++written;
  }
  std::atomic<int> written{0};

 private:
  FrameWriter& out_;
};

class FailingWriter final : public FrameWriter {
 public:
  void write(const Frame&) override {
    ++writes;
    throw ExecError(ExecErrorCode::frame_truncated, "the coordinator is gone");
  }
  std::atomic<int> writes{0};
};

void test_work_is_reported_every_interval() {
  RecordingWriter writer;
  WorkReports reports(writer, kInterval);
  {
    const WorkReports::Scope working(&reports);
    expect(eventually([&] { return writer.count() >= 2; }), "work is reported every interval");
  }
  const std::size_t reported = writer.count();
  expect(writer.all_working(), "work is reported as WORKING");
  std::this_thread::sleep_for(3 * kInterval);
  expect(writer.count() == reported, "nothing is reported after the work ended");
}

void test_short_work_and_no_work_report_nothing() {
  RecordingWriter writer;
  WorkReports reports(writer, kInterval);
  { const WorkReports::Scope working(&reports); }
  { const WorkReports::Scope working(nullptr); }
  std::this_thread::sleep_for(3 * kInterval);
  expect(writer.count() == 0, "work shorter than an interval is not reported");
}

void test_a_gone_coordinator_ends_the_reports() {
  FailingWriter writer;
  {
    WorkReports reports(writer, kInterval);
    const WorkReports::Scope working(&reports);
    expect(eventually([&] { return writer.writes >= 1; }), "work is reported");
    std::this_thread::sleep_for(3 * kInterval);
  }
  expect(writer.writes == 1, "reports end at the first failed write");
}

// A worker that answers HELLO with `protocol`, is sent one blob, and then
// runs `work` before it confirms the blob.
class ScriptedWorker {
 public:
  ScriptedWorker(FrameChannel& channel, ProtocolVersion protocol,
                 std::function<void(FrameWriter&)> work)
      : thread_([&channel, protocol, work = std::move(work)] {
          try {
            (void)channel.right_reader->read();  // HELLO
            channel.right_writer->write(make_hello_ack_frame(
                WorkerHelloAck{.protocol = protocol, .host = detect_host_facts()}));
            const std::optional<Frame> query = channel.right_reader->read();
            channel.right_writer->write(
                make_blob_answer_frame(std::get<BlobQuery>(blob_have_query_from_frame(*query))));
            while (true) {
              const std::optional<Frame> frame = channel.right_reader->read();
              if (!frame || frame->type == MessageType::blob_have) {
                break;
              }
            }
            work(*channel.right_writer);
            channel.right_writer->write(make_blob_answer_frame(BlobQuery{}));
            (void)channel.right_reader->read();
          } catch (const std::exception&) {
            // Cut off by the coordinator.
          }
        }) {}
  ~ScriptedWorker() { thread_.join(); }

 private:
  std::thread thread_;
};

struct TimedCoordinator {
  FrameChannel channel;
  TemporaryDirectory dir{"svp-work-reports"};
  BlobSource blob;
  std::atomic<int> cuts{0};

  TimedCoordinator() {
    write_file(dir.path / "blob", "the source");
    blob = describe_blob_file(dir.path / "blob");
  }

  // Sends the blob through a client timed by kLimit. With `second_client`,
  // through another client on the same session, which the first one
  // greeted (as resize piece encoding does).
  void send(bool second_client = false) {
    StallGuard stall(kLimit, [this] {
      ++cuts;
      ::shutdown(channel.fds[0], SHUT_RDWR);
    }, "the worker");
    WorkerSessionClient greeter(*channel.left_reader, *channel.left_writer);
    WorkerSessionClient other(*channel.left_reader, *channel.left_writer);
    WorkerSessionClient& client = second_client ? other : greeter;
    greeter.bound_by(&stall);
    other.bound_by(&stall);
    try {
      other.greeted(greeter.hello(CoordinatorHello{}));
      TransferStats stats;
      client.send_blobs({blob}, stats);
      client.shutdown();
    } catch (...) {
      // The worker's reads end too.
      channel.close_left();
      throw;
    }
  }
};

constexpr ProtocolVersion kOlderWorker{.major = kWorkerProtocolVersion.major,
                                       .minor = kWorkReportsMinorVersion - 1};

void test_a_reporting_worker_is_kept_however_long_it_works() {
  TimedCoordinator coordinator;
  const auto started = std::chrono::steady_clock::now();
  {
    const ScriptedWorker worker(coordinator.channel, kWorkerProtocolVersion, [](FrameWriter& out) {
      WorkReports reports(out, kInterval);
      const WorkReports::Scope working(&reports);
      std::this_thread::sleep_for(3 * kLimit);
    });
    coordinator.send();
  }
  expect(coordinator.cuts == 0 && std::chrono::steady_clock::now() - started >= 3 * kLimit,
         "a worker that reports WORKING is kept past the limit");
}

void test_a_second_client_reads_past_reports() {
  TimedCoordinator coordinator;
  std::atomic<int> reported{0};
  {
    const ScriptedWorker worker(coordinator.channel, kWorkerProtocolVersion,
                                [&reported](FrameWriter& out) {
                                  CountingWriter counted(out);
                                  {
                                    WorkReports reports(counted, kInterval);
                                    const WorkReports::Scope working(&reports);
                                    (void)eventually([&] { return counted.written >= 1; });
                                  }
                                  reported = counted.written.load();
                                });
    coordinator.send(true);
  }
  expect(reported >= 1, "the worker reported before it answered");
  expect(coordinator.cuts == 0, "a client on a greeted session reads past WORKING");
}

void test_a_worker_that_stops_reporting_is_cut_off() {
  TimedCoordinator coordinator;
  const ScriptedWorker worker(coordinator.channel, kWorkerProtocolVersion, [](FrameWriter&) {
    std::this_thread::sleep_for(3 * kLimit);
  });
  expect_worker_error(WorkerErrorCode::io, [&] { coordinator.send(); },
                      "a 1.4 worker silent at its work past the limit is cut off");
  expect(coordinator.cuts == 1, "the connection was cut once");
}

void test_an_older_workers_work_stays_untimed() {
  TimedCoordinator coordinator;
  {
    const ScriptedWorker worker(coordinator.channel, kOlderWorker, [](FrameWriter&) {
      std::this_thread::sleep_for(3 * kLimit);
    });
    coordinator.send();
  }
  expect(coordinator.cuts == 0, "a worker older than 1.4 is not timed at its work");
}

void test_working_is_strict_and_needs_protocol_1_4() {
  expect(speaks_work_reports(kWorkerProtocolVersion), "this protocol reports work");
  expect(!speaks_work_reports(kOlderWorker), "an older minor does not");
  expect(!speaks_work_reports(ProtocolVersion{.major = kWorkerProtocolVersion.major + 1,
                                              .minor = kWorkReportsMinorVersion}),
         "another major does not");
  Frame working = make_working_frame();
  working_from_frame(working);
  working.body["seconds"] = 1;
  svp::exec::test::expect_exec_error(ExecErrorCode::unknown_field,
                                     [&] { working_from_frame(working); },
                                     "WORKING carries nothing");
}

}  // namespace

int main() {
  std::signal(SIGPIPE, SIG_IGN);
  return svp::exec::test::run_tests(
      "svp-exec-worker-work-reports-tests",
      {
      {"work is reported every interval", test_work_is_reported_every_interval},
      {"short work and no work report nothing", test_short_work_and_no_work_report_nothing},
      {"a gone coordinator ends the reports", test_a_gone_coordinator_ends_the_reports},
      {"a reporting worker is kept however long it works",
       test_a_reporting_worker_is_kept_however_long_it_works},
      {"a second client reads past reports", test_a_second_client_reads_past_reports},
      {"a worker that stops reporting is cut off", test_a_worker_that_stops_reporting_is_cut_off},
      {"an older worker's work stays untimed", test_an_older_workers_work_stays_untimed},
      {"WORKING is strict and needs protocol 1.4", test_working_is_strict_and_needs_protocol_1_4},
      });
}
