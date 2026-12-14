// Read the sealed diagnostic stream. Only native TaskGraph, TaskResult,
// verification and window codecs decide whether the saved bytes are valid.
#include "blake3_stream.hpp"
#include "result_verification.hpp"
#include "svp/exec/scheduler.hpp"
#include "svp/vision/visual_entity_window_codec.hpp"
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>
using namespace svp::exec;
using json = nlohmann::json;
using ms = std::chrono::milliseconds;
void require(bool ok, const std::string &msg) {
  if (!ok)
    throw std::runtime_error(msg);
}
struct Reader {
  std::ifstream in;
  detail::Blake3Stream hash;
  explicit Reader(const std::string &file) : in(file, std::ios::binary) {
    require(in.good(), "missing stream");
  }
  json row() {
    std::string line;
    require(bool(std::getline(in, line)) && !in.eof(),
            "truncated measurement record");
    line += '\n';
    hash.update(std::as_bytes(std::span(line)));
    return json::parse(line);
  }
  FramePayload bytes(size_t n) {
    FramePayload v(n);
    if (n)
      require(bool(in.read(reinterpret_cast<char *>(v.data()), n)),
              "truncated payload");
    hash.update(v);
    return v;
  }
};
json window(Reader &reader, const json &proof) {
  auto v = reader.bytes(proof.at("bytes"));
  require(reader.in.peek() == EOF &&
              json(reader.hash.finalize()) == proof.at("blake3"),
          "inline digest");
  std::vector<std::uint8_t> encoded(v.size());
  std::memcpy(encoded.data(), v.data(), v.size());
  auto decoded = svp::vision::decode_visual_entity_window_outcome(encoded);
  require(decoded.decoded_timestamps_us ==
                  proof.at("decoded_us").get<std::vector<int64_t>>() &&
              decoded.frames_missed == proof.at("missed") &&
              decoded.frames_attempted == proof.at("requested_us").size(),
          "frame evidence");
  require(svp::vision::encode_visual_entity_window_outcome(decoded) == encoded,
          "window codec round-trip");
  return {{"digest", blake3_hex(reader.hash.finalize())},
          {"bytes", v.size()},
          {"ordinal", proof.at("ordinal")}};
}
struct NoWork final : Executor {
  std::string_view id() const override { return "verified-resume"; }
  size_t slots() const override { return 1; }
  void start(ExecutorEvents &) override {}
  void stop() override {}
  void assign(const TaskSpec &, const Lease &) override {
    throw std::logic_error("uncommitted task");
  }
  void cancel(std::string_view) override {
    throw std::logic_error("abandoned task");
  }
  void lease_expired(std::string_view) override {
    throw std::logic_error("lost task");
  }
};
json graph(Reader &reader, const json &proof) {
  std::vector<TaskNode> nodes;
  std::vector<CommittedResult> verified;
  SchedulerPolicy policy;
  std::size_t n = 0, grants = 0, commits = 0, rejections = 0, payloads = 0,
              bytes = 0;
  auto next = [&] {
    auto r = reader.row();
    require(r.at("seq") == n++, "sequence");
    return r;
  };
  auto header = next();
  require(header.at("kind") == "graph", "missing graph");
  json terminal;
  policy.speculative_duplicates = header.at("speculative");
  policy.max_idle_wait = ms(header.at("idle_ms").get<long>());
  policy.rejection_backoff = ms(header.at("backoff_ms").get<long>());
  policy.retry.quarantine_after_loss_events = header.at("quarantine_after");
  policy.retry.prefer_different_executor = header.at("prefer_other");
  json units = json::array(), events = json::array(), plan = json::array();
  detail::Blake3Stream digest;
  for (size_t index = 0; index < header.at("nodes").get<size_t>(); ++index) {
    auto r = next();
    require(r.at("kind") == "node", "plan incomplete");
    auto spec = task_spec_from_json(r.at("spec"));
    auto &rule = policy.task_types[spec.task_type];
    rule.max_attempts = r.at("attempt_limit");
    rule.lease.lease_floor = ms(r.at("lease_ms").get<long>());
    rule.lease.lease_factor = r.at("lease_factor");
    rule.lease.heartbeat_interval = ms(r.at("heartbeat_ms").get<long>());
    rule.lease.attempt_deadline_floor = ms(r.at("deadline_ms").get<long>());
    rule.lease.attempt_deadline_factor = r.at("deadline_factor");
    r.erase("wall_us");
    r.erase("seq");
    const std::string line = r.dump() + "\n";
    digest.update(std::as_bytes(std::span(line)));
    plan.push_back(r);
    nodes.push_back(
        {std::move(spec),
         {r.at("lane"), r.at("ordinals").get<std::vector<std::uint64_t>>()}});
  }
  TaskGraph dag(std::move(nodes));
  // These session identifiers are declared by the capacity sweep planners.
  // A completed sweep cancels its intentionally overprovisioned work queue.
  const std::set<std::string> calibration_ids = {
      "bs_dispatch_calibration", "bs_track_window_calibration",
      "bs_audio_calibration", "bs_ocr_calibration"};
  const bool calibration =
      dag.size() && calibration_ids.contains(dag.node(0).spec.build_session_id);
  bool cancelled = false;
  std::set<std::string> leased;
  for (;;) {
    auto r = next();
    auto kind = r.at("kind").get<std::string>();
    if (kind == "end") {
      terminal = r;
      cancelled = r.at("status") == "cancelled";
      require((r.at("status") == "succeeded" || (calibration && cancelled)) &&
                  r.at("attempts") == grants &&
                  r.at("rejected") == rejections &&
                  r.at("committed") == commits &&
                  commits + r.at("resumed").get<size_t>() == verified.size() &&
                  ((calibration && cancelled) ||
                   (verified.size() == dag.size() && leased.empty())),
              "incomplete terminal counts");
      break;
    }
    if (kind == "event") {
      const auto id = r.at("lease").get<std::string>();
      std::string event = r.at("event");
      if (event == "leased") {
        ++grants;
        require(leased.insert(id).second, "duplicate grant");
      } else if (event != "executor_quarantined")
        require(leased.erase(id) == 1, "grant missing");
      if (event == "committed")
        ++commits;
      if (event == "rejected")
        ++rejections;
      events.push_back(std::move(r));
      continue;
    }
    require(kind == "committed" || kind == "resumed", "unknown record");
    auto result = task_result_from_json(r.at("result"));
    const auto &node = dag.node(dag.find(result.task_id).value());
    std::vector<FramePayload> contents;
    for (const auto &ref : result.outputs) {
      contents.push_back(reader.bytes(ref.bytes));
      ++payloads;
      bytes += ref.bytes;
    }
    if (auto error = detail::find_result_defect(node.spec, result.attempt,
                                                result, contents))
      throw std::runtime_error(*error);
    r["offset"] =
        static_cast<std::streamoff>(reader.in.tellg()) -
        static_cast<std::streamoff>(std::accumulate(
            result.outputs.begin(), result.outputs.end(), std::uint64_t{0},
            [](auto total, const auto &ref) { return total + ref.bytes; }));
    units.push_back(std::move(r));
    verified.push_back(
        {std::move(result), std::move(contents), units.back().at("executor")});
  }
  require(reader.in.peek() == EOF && n == proof.at("records") &&
              blake3_hex(reader.hash.finalize()) ==
                  proof.at("blake3").get<std::string>(),
          "terminal digest or count");
  ManualClock clock;
  NoWork noop;
  Executor *lanes[] = {&noop};
  InMemoryResultCommitSink sink;
  if (!cancelled) {
    auto result = Scheduler(policy, clock)
                      .run(dag, lanes, sink, CancellationToken{}, {}, verified);
    require(result.status == BuildStatus::succeeded &&
                result.stats.resumed == dag.size(),
            "native resume");
  }
  return {{"calibration", calibration},
          {"cancelled", cancelled},
          {"outstanding_at_cancel", leased.size()},
          {"header", header},
          {"terminal", terminal},
          {"plan", plan},
          {"plan_b3", blake3_hex(digest.finalize())},
          {"events", events},
          {"units", units},
          {"verified", verified.size()},
          {"payloads", payloads},
          {"bytes", bytes},
          {"rejections", rejections}};
}
int main(int argc, char **argv) try {
  require(argc == 2, "usage: svp-bench-capture FILE < receipt");
  json proof;
  std::cin >> proof;
  Reader reader(argv[1]);
  std::cout << (proof.contains("ordinal") ? window(reader, proof)
                                          : graph(reader, proof))
                   .dump()
            << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
