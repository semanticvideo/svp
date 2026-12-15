// The worker_supply progress stage: the counting writer reports exactly the
// source's BLOB_PUT bytes that went out and forwards every frame unchanged;
// a supply run through supply_reporting_progress is reported as it goes and
// ends the worker's supply however it ends; the stage emits started, then
// throttled byte progress that never decreases and ends at its total, then
// completed or failed once every worker's supply has ended; nothing at all
// without workers. Under --max-workers only the workers started are counted:
// those tried first from the start, a replacement from when it begins, and
// the stage waits for a replacement until the cap is met or none will begin.

#include "workers/build_ended_message.hpp"
#include "workers/supply_progress.hpp"

#include "svp/builder/build_progress.hpp"
#include "svp/exec/frame.hpp"
#include "svp/exec/frame_limits.hpp"
#include "svp/exec/frame_stream.hpp"
#include "svp/exec/worker/blob_source.hpp"
#include "svp/exec/worker/coordinator_session.hpp"
#include "svp/exec/worker/transfer_messages.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

namespace builder = svp::builder;
namespace exec = svp::exec;
namespace worker = svp::exec::worker;
using builder::ProgressEventKind;
using builder::workers::BlobBytesCountingWriter;
using builder::workers::SuppliedSession;
using builder::workers::WorkerSupplies;
using builder::workers::WorkerSupplyProgress;
using std::chrono::milliseconds;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Test failed: " << message << "\n";
    std::exit(1);
  }
}

struct TemporaryDirectory {
  std::filesystem::path path;
  TemporaryDirectory() {
    std::string pattern =
        (std::filesystem::temp_directory_path() / "svp-supply-progress-XXXXXX").string();
    require(::mkdtemp(pattern.data()) != nullptr, "mkdtemp");
    path = pattern;
  }
  ~TemporaryDirectory() {
    std::error_code ignored;
    std::filesystem::remove_all(path, ignored);
  }
};

// `size` bytes of a fixed pattern, written to `file`; its BlobSource.
worker::BlobSource write_blob(const std::filesystem::path& file, std::size_t size,
                              unsigned char seed) {
  std::vector<std::byte> bytes(size);
  for (std::size_t index = 0; index < size; ++index) {
    bytes[index] = static_cast<std::byte>((index * 31U + seed) & 0xFFU);
  }
  std::ofstream out(file, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(size));
  require(static_cast<bool>(out), "write " + file.string());
  return worker::BlobSource{.ref = worker::blob_ref_for(std::span<const std::byte>(bytes)),
                            .file = file};
}

// A worker that lacks every blob it is first asked about, then holds each
// one it is asked to confirm.
class LackingThenHoldingWorker final : public exec::FrameReader {
 public:
  explicit LackingThenHoldingWorker(std::vector<worker::BlobRef> blobs)
      : lacking_(std::move(blobs)) {}
  std::optional<exec::Frame> read() override {
    if (!asked_) {
      asked_ = true;
      return worker::make_blob_answer_frame(worker::BlobQuery{.blobs = lacking_});
    }
    return worker::make_blob_answer_frame(worker::BlobQuery{});
  }

 private:
  std::vector<worker::BlobRef> lacking_;
  bool asked_ = false;
};

class RecordingWriter final : public exec::FrameWriter {
 public:
  void write(const exec::Frame& frame) override { frames.push_back(frame); }
  std::vector<exec::Frame> frames;
};

// A connection that drops while the third BLOB_PUT is written.
class DroppingWriter final : public exec::FrameWriter {
 public:
  void write(const exec::Frame& frame) override {
    if (frame.type == exec::MessageType::blob_put && ++blob_puts_ == 3) {
      throw std::runtime_error("the worker went away");
    }
  }

 private:
  int blob_puts_ = 0;
};

class RecordingSink final : public builder::BuildProgressSink {
 public:
  void emit(const builder::ProgressEvent& event) override {
    const std::lock_guard<std::mutex> lock(mutex_);
    events.push_back(event);
  }
  std::vector<builder::ProgressEvent> events;

 private:
  std::mutex mutex_;
};

// Small chunks, so one blob travels as several BLOB_PUT frames.
constexpr exec::FrameLimits kSmallChunks{.max_payload_bytes = 100};

// The blob part of a supply session (supply_worker_session's send_blobs),
// as prepare_worker runs it, on whatever writer it is given.
SuppliedSession send_supplied_blobs(exec::FrameReader& reader, exec::FrameWriter& writer,
                                    const WorkerSupplies& supplies) {
  worker::WorkerSessionClient client(reader, writer, kSmallChunks);
  SuppliedSession session;
  client.send_blobs(supplies.blobs, session.stats);
  return session;
}

std::vector<std::uint64_t> progress_currents(const RecordingSink& sink) {
  std::vector<std::uint64_t> currents;
  for (const builder::ProgressEvent& event : sink.events) {
    if (event.kind == ProgressEventKind::stage_progress) {
      currents.push_back(*event.current);
    }
  }
  return currents;
}

std::size_t count_kind(const RecordingSink& sink, ProgressEventKind kind) {
  std::size_t count = 0;
  for (const builder::ProgressEvent& event : sink.events) {
    count += event.kind == kind ? 1 : 0;
  }
  return count;
}

// A clock that moves a second each time it is read: nothing is throttled
// by time.
WorkerSupplyProgress::Hooks one_second_per_read() {
  auto now = std::make_shared<WorkerSupplyProgress::Clock::time_point>();
  return WorkerSupplyProgress::Hooks{.now = [now] {
    *now += std::chrono::seconds(1);
    return *now;
  }};
}

void test_counting_writer_reports_the_counted_blob_and_forwards_every_frame() {
  const TemporaryDirectory directory;
  const worker::BlobSource source = write_blob(directory.path / "source", 350, 7);
  const worker::BlobSource other = write_blob(directory.path / "other", 120, 11);
  WorkerSupplies supplies;
  supplies.blobs = {source, other};

  RecordingWriter plain;
  LackingThenHoldingWorker plain_worker({source.ref, other.ref});
  (void)send_supplied_blobs(plain_worker, plain, supplies);

  RecordingWriter inner;
  std::uint64_t counted_bytes = 0;
  std::size_t reports = 0;
  BlobBytesCountingWriter counting(inner, {source.ref}, [&](std::uint64_t bytes) {
    counted_bytes += bytes;
    ++reports;
  });
  LackingThenHoldingWorker counted_worker({source.ref, other.ref});
  (void)send_supplied_blobs(counted_worker, counting, supplies);

  require(counted_bytes == source.ref.bytes && reports == 4,
          "one report per chunk of the counted blob, adding up to its size");
  require(!plain.frames.empty() && inner.frames == plain.frames,
          "every frame is forwarded unchanged");
}

void test_counting_survives_a_failing_report() {
  RecordingWriter inner;
  BlobBytesCountingWriter counting(
      inner, {worker::BlobRef{.blake3 = {}, .bytes = 10}},
      [](std::uint64_t) { throw std::runtime_error("the progress sink failed"); });
  const exec::Frame chunk = worker::make_blob_chunk_frame(
      worker::BlobChunk{.blob = worker::BlobRef{.blake3 = {}, .bytes = 10}, .offset = 0},
      std::vector<std::byte>(10));
  try {
    counting.write(chunk);
  } catch (...) {
    require(false, "an error from the report never fails the transfer");
  }
  require(inner.frames.size() == 1, "the chunk still went out");
}

void test_a_dropped_connection_reaches_the_caller_and_is_not_counted() {
  const TemporaryDirectory directory;
  const worker::BlobSource source = write_blob(directory.path / "source", 350, 7);
  WorkerSupplies supplies;
  supplies.blobs = {source};

  DroppingWriter dropping;
  std::uint64_t counted_bytes = 0;
  BlobBytesCountingWriter counting(dropping, {source.ref},
                                   [&](std::uint64_t bytes) { counted_bytes += bytes; });
  LackingThenHoldingWorker lacking({source.ref});
  bool thrown = false;
  try {
    (void)send_supplied_blobs(lacking, counting, supplies);
  } catch (const std::runtime_error&) {
    thrown = true;
  }
  require(thrown, "the failed write reaches the caller");
  require(counted_bytes == 200, "the chunk that failed is not counted");

  // Through supply_reporting_progress, the failure ends the worker's supply
  // as not supplied: the only worker, so the stage fails.
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, source.ref.bytes, 1, one_second_per_read());
  progress.start();
  DroppingWriter again;
  LackingThenHoldingWorker lacking_again({source.ref});
  thrown = false;
  try {
    (void)builder::workers::supply_reporting_progress(send_supplied_blobs, lacking_again, again,
                                                      supplies, &progress, 0);
  } catch (const std::runtime_error&) {
    thrown = true;
  }
  require(thrown, "supply_reporting_progress rethrows");
  require(sink.events.back().kind == ProgressEventKind::stage_failed,
          "a supply that failed ends the stage as failed");
}

void test_a_supply_through_supply_reporting_progress_is_reported() {
  const TemporaryDirectory directory;
  const worker::BlobSource source = write_blob(directory.path / "source", 350, 7);
  WorkerSupplies supplies;
  supplies.blobs = {source};
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, source.ref.bytes, 1, one_second_per_read());
  progress.start();
  RecordingWriter connection;
  LackingThenHoldingWorker lacking({source.ref});
  const SuppliedSession session = builder::workers::supply_reporting_progress(
      send_supplied_blobs, lacking, connection, supplies, &progress, 0);

  require(session.stats.bytes_sent == source.ref.bytes, "the supply's own result comes back");
  const std::vector<std::uint64_t> currents = progress_currents(sink);
  require(currents == std::vector<std::uint64_t>{100, 200, 300, 350},
          "each chunk is reported as it goes out, ending at the total");
  require(sink.events.back().kind == ProgressEventKind::stage_completed &&
              sink.events.back().message == "1 of 1 worker(s) supplied",
          "the supply that returned ends the stage as completed");
}

void test_stage_reports_throttled_progress_and_completes_when_supplies_end() {
  RecordingSink sink;
  WorkerSupplyProgress::Clock::time_point now{};
  WorkerSupplyProgress progress(sink, 1000, 2,
                                WorkerSupplyProgress::Hooks{.now = [&now] { return now; }});
  progress.start();
  progress.sent(0, 300);  // the first bytes are always reported
  now += milliseconds(100);
  progress.sent(1, 300);  // 600: too soon after the last report
  now += milliseconds(500);
  progress.sent(1, 5);  // 605: late enough, and 1% (20 bytes) past 300
  now += milliseconds(600);
  progress.sent(1, 10);         // 615: late enough, but less than 1% past 605
  progress.supply_ended(0, true);  // worker 0 settles: 1000 + 315
  require(count_kind(sink, ProgressEventKind::stage_completed) == 0,
          "the stage stays open while a worker's supply goes on");
  progress.supply_ended(1, false);  // worker 1 failed: its share settles too

  require(sink.events.front().kind == ProgressEventKind::stage_started,
          "the stage starts first");
  require(sink.events.back().kind == ProgressEventKind::stage_completed &&
              sink.events.back().message == "1 of 2 worker(s) supplied",
          "it completes last, with how many workers were supplied");
  for (const builder::ProgressEvent& event : sink.events) {
    require(event.stage_id == builder::ProgressStageId::worker_supply,
            "every event belongs to worker_supply");
    if (event.kind == ProgressEventKind::stage_progress) {
      require(event.unit == "bytes" && event.total == 2000,
              "progress is in bytes of source size x workers");
    }
  }
  require(progress_currents(sink) == std::vector<std::uint64_t>{300, 605, 1315, 2000},
          "progress is throttled, never decreases, and ends at the total");
}

void test_an_ended_supply_is_settled_at_once() {
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 2, one_second_per_read());
  progress.start();
  progress.sent(0, 100);
  progress.supply_ended(0, true);
  require(progress_currents(sink).back() == 1000,
          "worker 0's whole share counts as soon as its supply ends");
  const std::size_t events = sink.events.size();
  progress.sent(0, 50);
  require(sink.events.size() == events, "a report after the supply ended emits nothing");
}

void test_reports_out_of_turn_change_nothing() {
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 2, one_second_per_read());
  progress.sent(0, 10);
  progress.supply_ended(0, true);
  require(sink.events.empty(), "nothing is emitted before start()");
  progress.start();
  progress.sent(0, 5000);
  require(progress_currents(sink).back() == 1000, "a worker never counts past its share");
  progress.supply_ended(0, true);
  progress.supply_ended(0, true);
  require(count_kind(sink, ProgressEventKind::stage_completed) == 0,
          "a worker whose supply ends twice still counts once");
  progress.supply_ended(1, false);
  progress.supply_ended(1, true);
  require(count_kind(sink, ProgressEventKind::stage_completed) == 1 &&
              sink.events.back().message == "1 of 2 worker(s) supplied",
          "one completed event, and the supplied count is not changed afterwards");
}

void test_end_states() {
  {
    RecordingSink sink;
    WorkerSupplyProgress progress(sink, 1000, 1,
                                  WorkerSupplyProgress::Hooks{.cancelled = [] { return true; }});
    progress.start();
    progress.supply_ended(0, true);
    require(sink.events.back().kind == ProgressEventKind::stage_failed &&
                sink.events.back().message ==
                    std::string(builder::workers::kBuildEndedBeforeReady) +
                        "; 1 of 1 worker(s) supplied",
            "a build that ended first fails the stage");
  }
  {
    RecordingSink sink;
    WorkerSupplyProgress progress(sink, 1000, 2);
    progress.start();
    progress.supply_ended(0, false);
    progress.supply_ended(1, false);
    require(sink.events.back().kind == ProgressEventKind::stage_failed,
            "no worker supplied fails the stage");
  }
  {
    RecordingSink sink;
    WorkerSupplyProgress progress(sink, 1000, 2);
    progress.start();
    progress.abandon("could not start preparing every worker");
    require(sink.events.back().kind == ProgressEventKind::stage_failed,
            "an abandoned stage fails");
    const std::size_t events = sink.events.size();
    progress.supply_ended(0, true);
    progress.supply_ended(1, true);
    progress.abandon("again");
    require(sink.events.size() == events, "nothing follows an abandoned stage");
  }
}

void test_concurrent_reports() {
  constexpr std::size_t kWorkers = 4;
  constexpr std::uint64_t kReports = 1000;
  constexpr std::uint64_t kChunk = 7;
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, kReports * kChunk, kWorkers);
  progress.start();
  std::vector<std::thread> threads;
  for (std::size_t index = 0; index < kWorkers; ++index) {
    threads.emplace_back([&progress, index] {
      for (std::uint64_t report = 0; report < kReports; ++report) {
        progress.sent(index, kChunk);
      }
      progress.supply_ended(index, true);
    });
  }
  for (std::thread& thread : threads) {
    thread.join();
  }
  const std::vector<std::uint64_t> currents = progress_currents(sink);
  for (std::size_t index = 1; index < currents.size(); ++index) {
    require(currents[index - 1] <= currents[index], "current never decreases");
  }
  require(!currents.empty() && currents.back() == kWorkers * kReports * kChunk,
          "current ends at the total");
  require(count_kind(sink, ProgressEventKind::stage_completed) == 1 &&
              sink.events.back().kind == ProgressEventKind::stage_completed,
          "exactly one completed event, last");
}

class ThrowingSink final : public builder::BuildProgressSink {
 public:
  void emit(const builder::ProgressEvent&) override { throw std::runtime_error("sink failed"); }
};

void test_a_failing_sink_never_reaches_the_supply() {
  ThrowingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 1);
  try {
    progress.start();
    progress.sent(0, 10);
    progress.supply_ended(0, true);
  } catch (...) {
    require(false, "what the sink throws stays in the progress reporting");
  }
}

void test_a_worker_that_throws_still_ends_its_supply() {
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 1);
  progress.start();
  try {
    const builder::workers::SupplyEndedOnExit supply_ended(&progress, 0);
    throw 42;  // not a std::exception, as a worker's preparation might
  } catch (...) {
  }
  // Guards the SupplyEndedOnExit destructor calling supply_ended.
  require(sink.events.back().kind == ProgressEventKind::stage_failed,
          "the stage closes, as failed, when the only worker's preparation throws");
}

void test_no_workers_emit_nothing() {
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 0);
  progress.start();
  progress.sent(0, 10);
  progress.supply_ended(0, true);
  require(sink.events.empty(), "no workers, no worker_supply events");
}

// Every stage_progress event in `events`, as (current, total).
std::vector<std::pair<std::uint64_t, std::uint64_t>> progress_points(
    const std::vector<builder::ProgressEvent>& events) {
  std::vector<std::pair<std::uint64_t, std::uint64_t>> points;
  for (const builder::ProgressEvent& event : events) {
    if (event.kind == ProgressEventKind::stage_progress) {
      points.emplace_back(*event.current, *event.total);
    }
  }
  return points;
}

void test_a_capped_stage_counts_the_workers_tried_first() {
  // Five pairings, two tried first (--max-workers 2): both are supplied, so
  // the cap is met and the stage closes at the last supply's end, with no
  // no_more_workers(); the three never started are never counted.
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 5, 2, one_second_per_read());
  progress.start();
  require(sink.events.front().message == "2 worker(s)", "the stage starts with the workers tried");
  progress.sent(0, 100);
  progress.supply_ended(0, true);
  progress.supply_ended(1, true);
  require(sink.events.back().kind == ProgressEventKind::stage_completed &&
              sink.events.back().message == "2 of 2 worker(s) supplied",
          "the stage completes once the workers tried have been supplied");
  require(progress_points(sink.events) ==
              std::vector<std::pair<std::uint64_t, std::uint64_t>>{
                  {100, 2000}, {1000, 2000}, {2000, 2000}},
          "the total is the source size x the workers tried, and current ends at it");
}

void test_a_replacement_adds_its_share_and_is_waited_for() {
  // Two tried first; worker 1 is not ready, so worker 2 replaces it.
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 3, 2, one_second_per_read());
  progress.start();
  progress.supply_ended(1, false);
  progress.begin(2);
  require(progress_points(sink.events).back() == std::pair<std::uint64_t, std::uint64_t>{1000, 3000},
          "the replacement's share is added to the total at once");
  const std::size_t events = sink.events.size();
  progress.begin(2);
  progress.begin(0);
  progress.begin(3);
  require(sink.events.size() == events,
          "begin for a worker already counted, or out of range, emits nothing");
  progress.supply_ended(0, true);
  require(count_kind(sink, ProgressEventKind::stage_completed) == 0,
          "the stage waits for the replacement's supply");
  progress.sent(2, 400);
  require(progress_points(sink.events).back() == std::pair<std::uint64_t, std::uint64_t>{2400, 3000},
          "the replacement's copy is reported");
  progress.supply_ended(2, true);
  require(sink.events.back().kind == ProgressEventKind::stage_completed &&
              sink.events.back().message == "2 of 3 worker(s) supplied",
          "the stage completes once the replacement has ended");
  const auto points = progress_points(sink.events);
  for (std::size_t index = 0; index < points.size(); ++index) {
    require(points[index].first <= points[index].second, "current never passes the total");
    require(index == 0 || points[index - 1].first <= points[index].first,
            "current never decreases");
  }
  require(points.back() == std::pair<std::uint64_t, std::uint64_t>{3000, 3000},
          "current ends at the total");
}

void test_a_replacement_begun_after_the_stage_closed_is_not_reported() {
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 3, 1, one_second_per_read());
  progress.start();
  progress.supply_ended(0, true);
  require(sink.events.back().kind == ProgressEventKind::stage_completed,
          "the stage closes with the only worker tried");
  const std::size_t events = sink.events.size();
  progress.begin(1);
  progress.sent(1, 10);
  progress.supply_ended(1, true);
  require(sink.events.size() == events, "nothing follows a closed stage");
}

void test_reports_for_a_worker_never_begun_are_ignored() {
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 3, 1, one_second_per_read());
  progress.start();
  progress.sent(2, 500);
  progress.supply_ended(2, true);
  require(sink.events.size() == 1, "a worker never begun is not reported");
  progress.supply_ended(0, false);
  progress.no_more_workers();
  require(sink.events.back().kind == ProgressEventKind::stage_failed &&
              sink.events.back().message == "0 of 1 worker(s) supplied",
          "a worker never begun neither closes the stage nor counts as supplied");
}

void test_expecting_every_worker_is_the_uncapped_stage() {
  // The same reports, with and without `expected`, and a begin() that
  // changes nothing when every worker is counted from the start.
  const auto run = [](std::optional<std::size_t> expected) {
    RecordingSink sink;
    std::optional<WorkerSupplyProgress> progress;
    if (expected) {
      progress.emplace(sink, 1000, 2, *expected, one_second_per_read());
    } else {
      progress.emplace(sink, 1000, 2, one_second_per_read());
    }
    progress->start();
    progress->sent(0, 300);
    progress->begin(1);
    progress->sent(1, 50);
    progress->supply_ended(0, true);
    progress->supply_ended(1, false);
    return std::move(sink.events);
  };
  const std::vector<builder::ProgressEvent> uncapped = run(std::nullopt);
  const std::vector<builder::ProgressEvent> expected = run(2);
  require(uncapped.size() == expected.size(), "the same number of events");
  for (std::size_t index = 0; index < uncapped.size(); ++index) {
    require(uncapped[index].kind == expected[index].kind &&
                uncapped[index].message == expected[index].message &&
                uncapped[index].current == expected[index].current &&
                uncapped[index].total == expected[index].total &&
                uncapped[index].unit == expected[index].unit,
            "the same events");
  }
  require(progress_points(uncapped) ==
              std::vector<std::pair<std::uint64_t, std::uint64_t>>{
                  {300, 2000}, {350, 2000}, {1050, 2000}, {2000, 2000}},
          "begin() for a worker counted from the start emits nothing");
}

void test_a_replacement_for_a_worker_not_supplied_is_waited_for() {
  // --max-workers 1: worker 0 is not supplied (it could not be reached), so
  // the stage stays open for worker 1, which replaces it.
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 3, 1, one_second_per_read());
  progress.start();
  progress.supply_ended(0, false);
  require(count_kind(sink, ProgressEventKind::stage_completed) == 0 &&
              count_kind(sink, ProgressEventKind::stage_failed) == 0,
          "the stage stays open while a replacement may still begin");
  progress.begin(1);
  require(progress_points(sink.events).back() == std::pair<std::uint64_t, std::uint64_t>{1000, 2000},
          "the replacement is counted");
  progress.supply_ended(1, true);
  require(sink.events.back().kind == ProgressEventKind::stage_completed &&
              sink.events.back().message == "1 of 2 worker(s) supplied",
          "the stage completes once the replacement has been supplied");
  const std::size_t events = sink.events.size();
  progress.no_more_workers();
  require(sink.events.size() == events, "no_more_workers() on a closed stage emits nothing");
}

void test_no_more_workers_closes_a_stage_left_waiting() {
  // --max-workers 1: worker 0 is not supplied and no pairing is left to
  // replace it.
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 2, 1, one_second_per_read());
  progress.start();
  progress.supply_ended(0, false);
  require(count_kind(sink, ProgressEventKind::stage_failed) == 0,
          "the stage waits for a replacement");
  progress.no_more_workers();
  require(sink.events.back().kind == ProgressEventKind::stage_failed &&
              sink.events.back().message == "0 of 1 worker(s) supplied",
          "with no replacement to come, the stage fails");
}

void test_no_more_workers_without_a_cap_changes_nothing() {
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 2, one_second_per_read());
  progress.start();
  progress.supply_ended(0, false);
  std::size_t events = sink.events.size();
  progress.no_more_workers();
  require(sink.events.size() == events, "it does not close a stage still waiting for a supply");
  progress.supply_ended(1, true);
  require(sink.events.back().kind == ProgressEventKind::stage_completed &&
              sink.events.back().message == "1 of 2 worker(s) supplied",
          "the stage closes at the last supply's end, as before");
  events = sink.events.size();
  progress.no_more_workers();
  require(sink.events.size() == events, "nor does anything once the stage has closed");
}

void test_hooks_alone_select_the_uncapped_constructor() {
  // `expected` comes only with hooks, so a braced {} is always the hooks,
  // never `expected` 0 (which would silence the stage).
  static_assert(!std::is_constructible_v<WorkerSupplyProgress, builder::BuildProgressSink&,
                                         std::uint64_t, std::size_t, std::size_t>);
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 2, {});
  progress.start();
  require(!sink.events.empty() && sink.events.front().message == "2 worker(s)",
          "(sink, bytes, workers, {}) counts every worker");
}

void test_a_settled_point_is_not_emitted_twice() {
  RecordingSink sink;
  WorkerSupplyProgress progress(sink, 1000, 1, one_second_per_read());
  progress.start();
  progress.sent(0, 1000);
  progress.supply_ended(0, true);
  require(progress_points(sink.events) ==
              std::vector<std::pair<std::uint64_t, std::uint64_t>>{{1000, 1000}},
          "a worker sent in full adds no second identical point when its supply ends");
}

}  // namespace

int main() {
  test_counting_writer_reports_the_counted_blob_and_forwards_every_frame();
  test_counting_survives_a_failing_report();
  test_a_dropped_connection_reaches_the_caller_and_is_not_counted();
  test_a_supply_through_supply_reporting_progress_is_reported();
  test_stage_reports_throttled_progress_and_completes_when_supplies_end();
  test_an_ended_supply_is_settled_at_once();
  test_reports_out_of_turn_change_nothing();
  test_end_states();
  test_concurrent_reports();
  test_a_failing_sink_never_reaches_the_supply();
  test_a_worker_that_throws_still_ends_its_supply();
  test_no_workers_emit_nothing();
  test_a_capped_stage_counts_the_workers_tried_first();
  test_a_replacement_adds_its_share_and_is_waited_for();
  test_a_replacement_begun_after_the_stage_closed_is_not_reported();
  test_reports_for_a_worker_never_begun_are_ignored();
  test_expecting_every_worker_is_the_uncapped_stage();
  test_a_replacement_for_a_worker_not_supplied_is_waited_for();
  test_no_more_workers_closes_a_stage_left_waiting();
  test_no_more_workers_without_a_cap_changes_nothing();
  test_hooks_alone_select_the_uncapped_constructor();
  test_a_settled_point_is_not_emitted_twice();
  std::cout << "supply progress tests passed\n";
  return 0;
}
