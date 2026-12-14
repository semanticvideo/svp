// Scheduler-only simulation. No synthetic payload or digest is ever used to
// infer package equality.
#include "svp/exec/output_digest.hpp"
#include "svp/exec/scheduler.hpp"
#include <deque>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <set>
using namespace svp::exec;
using json = nlohmann::json;
using ms = std::chrono::milliseconds;
struct Event {
  ExecutorEvents *inbox;
  std::string lease;
  AttemptOutput output;
  bool heartbeat = false;
  std::string refusal;
};
struct Simulation {
  ManualClock time;
  std::multimap<ms, Event> pending;
  json events = json::array();
};
static Simulation *current;
static std::map<std::string, AttemptOutput> saved;

void advance_replay_clock(ms timeout) {
  auto &s = *current;
  // A rejected lease can leave only the production backoff timer pending.
  s.time.advance(
      s.pending.empty()
          ? timeout
          : std::min(timeout, s.pending.begin()->first - s.time.now()));
  while (!s.pending.empty() && s.pending.begin()->first <= s.time.now()) {
    auto e = s.pending.extract(s.pending.begin());
    auto &v = e.mapped();
    if (!v.inbox)
      continue; // A lane became eligible at this tick.
    if (!v.refusal.empty())
      v.inbox->attempt_rejected(
          v.lease, v.refusal.substr(0, v.refusal.find(':')), v.refusal);
    else if (v.heartbeat)
      v.inbox->lease_heartbeat(v.lease);
    else
      v.inbox->attempt_finished(v.lease, std::move(v.output));
  }
}
// Dispatch the original graph through svp-exec. Restrict each executor to
// captured task types and recorded slot/readiness transitions. Callers supply
// costs in milliseconds separately from the task graph and policy.
struct ScheduleLane final : Executor {
  std::string name;
  LossQuarantine quarantine;
  bool dynamic;
  std::map<std::string, ms> first;
  std::map<ms, size_t> capacity;
  json costs;
  std::map<std::string, std::deque<std::pair<ms, std::string>>> refusals;
  ExecutorEvents *queue = nullptr;
  ScheduleLane(const json &entry, const json &service)
      : name(entry.at("id")),
        quarantine(entry.at("quarantine") == "never"
                       ? LossQuarantine::never
                       : LossQuarantine::after_repeated_losses),
        dynamic(entry.at("dynamic")), costs(service) {
    for (const auto &row : entry.at("capacity")) {
      const auto at = ms(row.at(0).get<long>());
      capacity[at] = row.at(1);
      if (at > ms::zero())
        current->pending.emplace(at, Event{nullptr, {}, {}});
    }
    for (const auto &[kind, time] : entry.at("first").items())
      first[kind] = ms(time.get<long>());
    for (const auto &[key, t] : first)
      if (t > ms::zero())
        current->pending.emplace(t, Event{nullptr, {}, {}});
    for (const auto &r : entry.value("declined", json::array()))
      refusals[r.at(0).get<std::string>()].emplace_back(
          ms(r.at(1).get<long>()), r.at(2).get<std::string>());
  }
  std::string_view id() const override { return name; }
  bool dynamic_capacity() const override { return dynamic; }
  LossQuarantine loss_quarantine() const override { return quarantine; }
  size_t slots() const override {
    auto it = capacity.upper_bound(current->time.now());
    return it == capacity.begin() ? 0 : std::prev(it)->second;
  }
  bool accepts(const TaskSpec &s) const override {
    auto i = first.find(s.task_type);
    return i != first.end() && i->second <= current->time.now() &&
           (costs.contains(s.task_id) || refusals.contains(s.task_id));
  }
  void start(ExecutorEvents &e) override { queue = &e; }
  void stop() override {}
  void cancel(std::string_view lease) override {
    std::erase_if(current->pending, [&](const auto &entry) {
      const auto &event = entry.second;
      return event.inbox == queue && event.lease == lease;
    });
  }
  void lease_expired(std::string_view lease) override { cancel(lease); }
  void assign(const TaskSpec &s, const Lease &lease) override {
    auto &sim = *current;
    const auto begin = sim.time.now();
    if (auto i = refusals.find(s.task_id); i != refusals.end()) {
      const auto [delay, reason] = i->second.front();
      i->second.pop_front();
      if (i->second.empty())
        refusals.erase(i);
      sim.pending.emplace(begin + delay,
                          Event{queue, lease.lease_id, {}, false, reason});
      return;
    }
    const auto end = begin + ms(costs.at(s.task_id).get<long>());
    if (end < begin)
      throw std::logic_error("negative duration");
    auto out = saved.at(s.task_id);
    out.result.attempt = lease.attempt;
    for (auto t = begin + lease.heartbeat_interval; t < end;
         t += lease.heartbeat_interval)
      sim.pending.emplace(t, Event{queue, lease.lease_id, {}, true});
    sim.pending.emplace(end, Event{queue, lease.lease_id, std::move(out)});
    sim.events.push_back(
        {s.task_type, s.task_id, name, begin.count(), end.count()});
  }
};
json dispatch_capture(const json &input) {
  Simulation sim;
  current = &sim;
  std::vector<TaskNode> nodes;
  SchedulerPolicy policy;
  auto &head = input.at("header");
  policy.max_idle_wait = ms(head.at("idle_ms").get<long>());
  policy.rejection_backoff = ms(head.at("backoff_ms").get<long>());
  policy.speculative_duplicates = head.at("speculative");
  policy.retry.prefer_different_executor = head.at("prefer_other");
  policy.retry.quarantine_after_loss_events = head.at("quarantine_after");
  for (const auto &r : input.at("plan")) {
    auto spec = task_spec_from_json(r.at("spec"));
    auto &rule = policy.task_types[spec.task_type];
    rule.max_attempts = r.at("attempt_limit");
    rule.lease.lease_floor = ms(r.at("lease_ms").get<long>());
    rule.lease.lease_factor = r.at("lease_factor");
    rule.lease.heartbeat_interval = ms(r.at("heartbeat_ms").get<long>());
    rule.lease.attempt_deadline_floor = ms(r.at("deadline_ms").get<long>());
    rule.lease.attempt_deadline_factor = r.at("deadline_factor");
    nodes.push_back(
        {std::move(spec),
         {r.at("lane"), r.at("ordinals").get<std::vector<uint64_t>>()}});
  }
  TaskGraph dag(std::move(nodes));
  std::vector<std::unique_ptr<ScheduleLane>> lanes;
  std::vector<Executor *> refs;
  for (auto &lane : input.at("executors")) {
    lanes.push_back(std::make_unique<ScheduleLane>(
        lane, input.at("costs").at(lane.at("id").get<std::string>())));
    refs.push_back(lanes.back().get());
  }
  InMemoryResultCommitSink sink;
  auto result =
      Scheduler(policy, sim.time).run(dag, refs, sink, CancellationToken{});
  if (result.status != BuildStatus::succeeded || sink.size() != dag.size())
    throw std::runtime_error(result.failure ? result.failure->message
                                            : "incomplete graph");
  for (const auto &[task, expected] : saved) {
    auto actual = sink.find(task);
    auto result = expected.result;
    if (!actual || actual->payloads != expected.payloads)
      throw std::runtime_error("committed payload differs: " + task);
    result.attempt = actual->result.attempt;
    if (encode_task_result(actual->result) != encode_task_result(result))
      throw std::runtime_error("committed result differs: " + task);
  }
  return {{"rejected", result.stats.leases_rejected},
          {"deadlines_exceeded", result.stats.deadlines_exceeded},
          {"leases_expired", result.stats.leases_expired},
          {"wall", sim.time.now().count()},
          {"tasks", sim.events},
          {"committed", sink.size()}};
}

int main() try {
  json request;
  std::cin >> request;
  for (const auto &row : request.at("outputs")) {
    auto result = task_result_from_json(row.at("result"));
    const auto task = result.task_id;
    std::ifstream input(row.at("payload").get<std::string>(), std::ios::binary);
    if (!input.seekg(row.at("offset").get<std::streamoff>()))
      throw std::runtime_error("cannot open result payload: " + task);
    std::vector<FramePayload> payloads;
    for (const auto &ref : result.outputs) {
      auto &bytes = payloads.emplace_back(ref.bytes);
      if (!input.read(reinterpret_cast<char *>(bytes.data()), bytes.size()) ||
          make_artifact_ref(bytes, ref.media_type, ref.role) != ref)
        throw std::runtime_error("invalid result payload: " + task);
    }
    if (compute_output_digest(result.outputs) != result.output_digest ||
        !saved
             .emplace(task,
                      AttemptOutput{std::move(result), std::move(payloads)})
             .second)
      throw std::runtime_error("invalid or duplicate result: " + task);
  }
  if (saved.size() != request.at("plan").size())
    throw std::runtime_error("incomplete scheduler input");
  std::cout << dispatch_capture(request).dump() << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
