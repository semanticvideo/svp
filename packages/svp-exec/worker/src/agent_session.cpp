#include "chunk_forward.hpp"

#include "svp/exec/worker/agent_session.hpp"

#include "svp/exec/exec_error.hpp"
#include "svp/exec/fd_frame_io.hpp"
#include "svp/exec/lease_frames.hpp"
#include "svp/exec/task_frames.hpp"
#include "svp/exec/worker/blob_receiver.hpp"
#include "svp/exec/worker/fleet_member_messages.hpp"
#include "svp/exec/worker/relay_messages.hpp"
#include "svp/exec/worker/stall_limits.hpp"
#include "svp/exec/worker/stay_awake.hpp"
#include "svp/exec/worker/transfer_messages.hpp"
#include "svp/exec/worker/work_reports.hpp"
#include "svp/exec/worker/worker_error.hpp"

#include <dispatch/dispatch.h>

#include <algorithm>
#include <condition_variable>
#include <fstream>
#include <csignal>
#include <map>
#include <memory>
#include <mutex>
#include <sys/socket.h>
#include <thread>
#include <utility>

namespace svp::exec::worker {
namespace {

constexpr std::uint64_t kBytesPerMiB = 1024ULL * 1024ULL;

// Appended to the worker session id to name the agent's own pin holder: the
// session process pins under the bare session id (CasTaskArtifactAccess),
// and a holder id is live in one place only.
constexpr std::string_view kAgentPinHolderSuffix = ".agent";

Frame error_frame(std::string_view code, std::string_view message) {
  return Frame{.type = MessageType::error,
               .body = nlohmann::json{{"code", std::string(code)},
                                      {"message", std::string(message)}},
               .payloads = {}};
}

class AgentSession {
 public:
  AgentSession(AgentCore& core, FrameWriter& output, std::string session_id,
               std::function<void()> close_input, std::string coordinator_id,
               CoordinatorResolver resolve = {})
      : resolve_(std::move(resolve)),
        core_(core),
        output_(output),
        session_id_(std::move(session_id)),
        named_coordinator_(!coordinator_id.empty()),
        coordinator_id_(coordinator_id.empty() ? session_id_ : std::move(coordinator_id)),
        close_input_(std::move(close_input)),
        scratch_(core.layout().sessions() / session_id_),
        cas_(core.cas()) {}

  ~AgentSession() { finish(); }

  AgentSession(const AgentSession&) = delete;
  AgentSession& operator=(const AgentSession&) = delete;

  AgentSessionEnd run(FrameReader& input) {
    std::optional<Frame> first;
    try {
      first = input.read();
    } catch (const ExecError& error) {
      send_error("protocol_error", error.what());
      return AgentSessionEnd::protocol_error;
    }
    if (!first) {
      return AgentSessionEnd::input_closed;
    }
    if (first->type != MessageType::hello) {
      send_error("protocol_error", "a session starts with HELLO, got " +
                                       std::string(message_type_name(first->type)));
      return AgentSessionEnd::protocol_error;
    }
    try {
      hello_ = hello_from_frame(*first);
    } catch (const ExecError& error) {
      send_error("protocol_error", error.what());
      return AgentSessionEnd::protocol_error;
    }
    if (resolve_) {
      std::string coordinator_id;
      try {
        coordinator_id = resolve_(hello_);
      } catch (const WorkerError& error) {
        send_error(worker_error_code_name(error.code()), error.what());
        return AgentSessionEnd::protocol_error;
      }
      named_coordinator_ = !coordinator_id.empty();
      coordinator_id_ = named_coordinator_ ? coordinator_id : session_id_;
    }
    const std::optional<SessionRefusal> refusal = evaluate_hello(hello_, core_.options().host);
    output_.write(make_hello_ack_frame(core_.describe(hello_.runtime_id, refusal)));
    if (refusal) {
      return AgentSessionEnd::refused;
    }
    if (speaks_work_reports(hello_.protocol)) {
      work_reports_.emplace(output_, kProgressReportInterval);
    }

    ChunkForward sending;
    const bool measure = svp::progress::measurement_enabled();
    while (true) {
      measure::FrameScope measurement(measure);
      std::optional<Frame> frame;
      try {
        frame = input.read();
        measurement.read_finished();
        if (frame) sending.drain();
      } catch (const ExecError& error) {
        send_error("protocol_error", error.what());
        return AgentSessionEnd::protocol_error;
      }
      if (!frame) {
        return lost() ? AgentSessionEnd::session_process_lost : AgentSessionEnd::input_closed;
      }
      try {
        if (frame->type == MessageType::shutdown) {
          forward_shutdown();
          return AgentSessionEnd::shutdown;
        }
        handle(*frame, measure ? &measurement : nullptr, sending);
      } catch (const WorkerError& error) {
        send_error(worker_error_code_name(error.code()), error.what());
        return AgentSessionEnd::protocol_error;
      } catch (const ExecError& error) {
        send_error("protocol_error", error.what());
        return AgentSessionEnd::protocol_error;
      }
    }
  }

  void finish() {
    if (finished_) {
      return;
    }
    finished_ = true;
    {
      const std::lock_guard lock(mutex_);
      ending_ = true;
    }
    if (process_) {
      ::shutdown(process_->fd, SHUT_WR);
      std::unique_lock lock(mutex_);
      if (!relay_done_.wait_for(lock, core_.options().shutdown_grace,
                                [&] { return relay_finished_; })) {
        ::kill(process_->pid, SIGKILL);
      }
      lock.unlock();
      if (relay_.joinable()) {
        relay_.join();
      }
      // Before the process is reaped, so its pid cannot name another process.
      core_.session_memory().detach(session_id_);
      (void)finish_session_process(*process_, std::chrono::milliseconds{0});
      process_.reset();
    }
    core_.ledger().release_session(session_id_);
    core_.slots().release_session(session_id_);
    if (forward_) {
      forward_->close();
      forward_.reset();
    }
    core_.relays().end_session(session_id_);
    receiver_.reset();
    std::error_code error;
    std::filesystem::remove_all(scratch_, error);
    // This session's process has exited and its pins with it: what was
    // released (by this session or another) may be deletable now.
    pins_.reset();
    (void)core_.released().sweep(cas_);
    core_.enforce_cache_budget();
  }

 private:
  void handle(Frame& frame, const measure::FrameScope* measurement, ChunkForward& sending) {
    switch (frame.type) {
      case MessageType::runtime_have: {
        const Blake3Digest runtime_id = runtime_query_from_frame(frame);
        output_.write(make_runtime_answer_frame(
            RuntimeAnswer{.runtime_id = runtime_id, .present = core_.runtimes().has(runtime_id)}));
        return;
      }
      case MessageType::runtime_put: {
        const RuntimePut put = runtime_put_from_frame(frame);
        const WorkReports::Scope working(work_reports());
        core_.runtimes().install_from_cas(put.runtime_id, put.manifest, put.components, cas_);
        if (core_.options().runtime_installed) {
          core_.options().runtime_installed();
        }
        return;
      }
      case MessageType::blob_have: {
        const BlobHaveQuery query = blob_have_query_from_frame(frame);
        if (const auto* blobs = std::get_if<BlobQuery>(&query)) {
          BlobQuery missing;
          std::vector<BlobRef> present;
          for (const BlobRef& blob : blobs->blobs) {
            pin(blob.blake3);
            if (!cas_.has(blob.blake3)) {
              missing.blobs.push_back(blob);
            } else {
              // Declared for use: the most recently used for eviction.
              cas_.refresh(blob.blake3);
              present.push_back(blob);
            }
          }
          end_forward_of_present(present);
          output_.write(make_blob_answer_frame(missing));
        } else {
          ModelBundleQuery missing;
          for (const Blake3Digest& bundle : std::get<ModelBundleQuery>(query).bundles) {
            if (!core_.models().has(bundle)) {
              missing.bundles.push_back(bundle);
            }
          }
          output_.write(make_model_bundle_answer_frame(missing));
        }
        return;
      }
      case MessageType::blob_put: {
        const BlobPut put = blob_put_from_frame(frame);
        if (const auto* chunk = std::get_if<BlobChunk>(&put)) {
          BlobMeasure* timing = nullptr;
          if (measurement) {
            timing = &timings_[chunk->blob];
            timing->received(*measurement);
          }
          // The coordinator waits on the chunk that completes a blob: the
          // blob is verified, stored, and passed on before the next frame
          // is read. Before it, the coordinator is still sending and reads
          // no report.
          const bool completes_blob =
              chunk->offset + frame.payloads.front().size() >= chunk->blob.bytes;
          const WorkReports::Scope working(completes_blob ? work_reports() : nullptr);
          // A session whose ticket no relay connection claimed is sent the
          // blobs by the coordinator instead, and feeds its ticket's
          // forward itself.
          if (!forward_) {
            if (const std::shared_ptr<RelayTicket> ticket = core_.relays().ticket_of(session_id_)) {
              forward_ = ticket->take_forward_if_unclaimed();
            }
          }
          sending.receive(forward_, receiver(), timing, *chunk, frame.payloads.front(), false);
          if (timing && completes_blob) timings_.erase(chunk->blob);
          if (completes_blob && forward_ && forward_->all_passed()) {
            // The next worker's confirmation; how it went reaches the
            // coordinator through that worker's RELAY_WAIT.
            (void)forward_->finish();
            forward_.reset();
          }
        } else {
          const ModelBundlePut& bundle = std::get<ModelBundlePut>(put);
          const WorkReports::Scope working(work_reports());
          core_.models().install_from_cas(bundle.lock, bundle.manifest, cas_);
        }
        return;
      }
      case MessageType::assign:
        assign(frame);
        return;
      case MessageType::blob_get:
        send_blob(blob_get_from_frame(frame));
        return;
      case MessageType::blob_release: {
        std::vector<Blake3Digest> digests;
        for (const BlobRef& blob : blob_release_from_frame(frame)) {
          digests.push_back(blob.blake3);
        }
        core_.released().release(coordinator_id_, digests);
        (void)core_.released().sweep(cas_);
        return;
      }
      case MessageType::fleet_member: {
        const MemberKeyIssue issue = member_key_issue_from_frame(frame);
        MemberKeyAnswer answer;
        if (!named_coordinator_) {
          answer.message = "a member key is accepted only on a session whose pairing is proven";
        } else if (!core_.options().store_member_key) {
          answer.message = "this worker has no fleet join credential";
        } else {
          answer.message = core_.options().store_member_key(issue.join_id, issue.member_key);
          answer.stored = answer.message.empty();
        }
        output_.write(make_member_key_answer_frame(answer));
        return;
      }
      case MessageType::relay_accept: {
        const RelayAccept accept = relay_accept_from_frame(frame);
        require_proven_for_relay();
        // Pinned before they arrive, as BLOB_HAVE pins what it names, so the
        // blobs the relay stores are not evicted before they are used.
        for (const BlobRef& blob : accept.blobs) {
          pin(blob.blake3);
        }
        output_.write(make_relay_accept_answer_frame(core_.relays().accept(session_id_, accept)));
        return;
      }
      case MessageType::relay_forward:
        relay_forward(relay_forward_from_frame(frame));
        return;
      case MessageType::relay_wait: {
        relay_wait_from_frame(frame);
        require_proven_for_relay();
        const std::shared_ptr<RelayTicket> ticket = core_.relays().ticket_of(session_id_);
        if (!ticket) {
          throw WorkerError(WorkerErrorCode::protocol,
                            "RELAY_WAIT in a session that accepted no relay ticket");
        }
        output_.write(make_relay_wait_report_frame(ticket->wait([this](std::uint64_t received) {
          output_.write(make_relay_wait_report_frame(RelayWaitReport{.received = received}));
        })));
        return;
      }
      case MessageType::cancel: {
        const std::string lease_id = lease_id_from_cancel_frame(frame);
        release(lease_id);
        if (child_writer_) {
          write_to_child(frame);
        }
        return;
      }
      default:
        throw WorkerError(WorkerErrorCode::protocol,
                          "unexpected " + std::string(message_type_name(frame.type)) +
                              " frame from the coordinator");
    }
  }

  // A blob answered present here that the forward this session feeds from
  // its own BLOB_PUT has still to pass is not sent by the coordinator, so the
  // forward never passes it: that forward ends now, and the worker after
  // this one is sent its copy another way instead of waiting for it. A blob
  // already passed on (the coordinator confirming it) changes nothing.
  void end_forward_of_present(const std::vector<BlobRef>& present) {
    if (present.empty()) {
      return;
    }
    if (!forward_) {
      const std::shared_ptr<RelayTicket> ticket = core_.relays().ticket_of(session_id_);
      if (!ticket || !ticket->forward()) {
        return;
      }
      forward_ = ticket->take_forward_if_unclaimed();
      if (!forward_) {
        return;
      }
    }
    if (std::ranges::any_of(present,
                            [this](const BlobRef& blob) { return forward_->still_to_pass(blob); })) {
      forward_->close();
      forward_.reset();
    }
  }

  void require_proven_for_relay() const {
    if (!named_coordinator_) {
      throw WorkerError(WorkerErrorCode::refused,
                        "a source relay is taken only on a session whose pairing is proven");
    }
  }

  // RELAY_FORWARD: the forward feeds on this session's ticket when it
  // accepted one, else on this session's own BLOB_PUT.
  void relay_forward(const RelayForwardRequest& request) {
    require_proven_for_relay();
    const std::shared_ptr<RelayTicket> ticket = core_.relays().ticket_of(session_id_);
    if (forward_ || (ticket && ticket->forward())) {
      throw WorkerError(WorkerErrorCode::protocol, "this session already forwards a relay");
    }
    RelayForwardAnswer answer;
    try {
      auto forward = std::make_shared<RelayForward>(
          core_.relays().dial(request.to, request.ticket, core_.options().frame_limits),
          request.ticket, request.blobs, core_.relays().stall_limit());
      if (!ticket) {
        forward_ = std::move(forward);
        answer.connected = true;
      } else if (ticket->set_forward(forward)) {
        answer.connected = true;
      } else {
        forward->close();
        answer.reason = "this worker's own relay no longer takes a forward";
      }
    } catch (const std::exception& error) {
      answer.reason = error.what();
    }
    output_.write(make_relay_forward_answer_frame(answer));
  }

  // Pins `digest` for this session, before its presence is answered, so a
  // concurrent release either sees the pin or has already deleted the blob
  // (which is then reported missing), and claims it for this session's
  // coordinator (released_blobs.hpp).
  void pin(const Blake3Digest& digest) {
    hold(digest);
    // A session that names no coordinator could never give its claim back
    // from another session; its pins alone protect what it uses.
    if (named_coordinator_) {
      core_.released().claim(coordinator_id_, digest);
    }
  }

  // Pins `digest` for this session without claiming it. Pinning is best
  // effort, like every cache pin (RC2 §20.5.2): without a pin set the
  // session runs unpinned.
  void hold(const Blake3Digest& digest) {
    if (!pins_ && !pins_failed_) {
      CacheResult<CasPinSet> pins =
          cas_.pin_set(session_id_ + std::string(kAgentPinHolderSuffix));
      if (pins) {
        pins_.emplace(std::move(pins).value());
      } else {
        pins_failed_ = true;
      }
    }
    if (pins_) {
      (void)pins_->add(digest);
    }
  }

  BlobReceiver& receiver() {
    if (!receiver_) {
      receiver_ = std::make_unique<BlobReceiver>(cas_);
    }
    return *receiver_;
  }

  void assign(const Frame& frame) {
    const LeasedAssignment assignment = leased_assignment_from_frame(frame);
    ensure_session_process();
    const auto declared = hello_.capacity.find(assignment.spec.task_type);
    const AdmissionDecision slots = core_.slots().try_take(SlotRequest{
        .coordinator = coordinator_id_,
        .session = session_id_,
        .lease_id = assignment.lease.lease_id,
        .task_type = assignment.spec.task_type,
        .declared_slots = declared == hello_.capacity.end() ? 0 : declared->second});
    const auto measure_decision = [&](const AdmissionDecision& admission) noexcept {
      if (!progress::measurement_enabled()) return;
      try {
        progress::measurement_log("admission", nlohmann::json{
            {"session", session_id_}, {"lease", assignment.lease.lease_id},
            {"task", assignment.spec.task_id}, {"type", assignment.spec.task_type},
            {"declared", declared == hello_.capacity.end() ? 0 : declared->second},
            {"required_mb", assignment.spec.resources.est_peak_rss_mb},
            {"admitted", admission.admitted}, {"code", admission.code},
            {"wall_us", progress::measurement_wall_us()}}.dump());
      } catch (...) { /* No change to the admission on a logging error. */ }
    };
    if (!slots.admitted) {
      measure_decision(slots);
      output_.write(make_reject_frame(LeaseRejection{.lease_id = assignment.lease.lease_id,
                                                     .code = slots.code,
                                                     .message = slots.message}));
      return;
    }
    const std::uint64_t required = assignment.spec.resources.est_peak_rss_mb * kBytesPerMiB;
    const AdmissionDecision decision = core_.ledger().try_admit(
        LeaseAdmission{.session = session_id_,
                       .lease_id = assignment.lease.lease_id,
                       .task_type = assignment.spec.task_type,
                       .required_bytes = required},
        core_.memory(),
        [this](std::string_view session) { return core_.session_memory().in_use(session); });
    measure_decision(decision);
    if (!decision.admitted) {
      core_.slots().release(session_id_, assignment.lease.lease_id);
      output_.write(make_reject_frame(LeaseRejection{.lease_id = assignment.lease.lease_id,
                                                     .code = decision.code,
                                                     .message = decision.message}));
      return;
    }
    {
      const std::lock_guard lock(mutex_);
      leases_[{assignment.spec.task_id, assignment.lease.attempt}] = assignment.lease.lease_id;
    }
    write_to_child(frame);
  }

  // BLOB_GET: the blobs answer, then the blob in BLOB_PUT chunks.
  void send_blob(const BlobRef& blob) {
    // Before the presence check, so neither a release nor another session's
    // eviction removes it before it is opened. Fetching is not declaring,
    // so it is not claimed.
    hold(blob.blake3);
    CacheResult<std::ifstream> opened =
        cas_.has(blob.blake3) ? cas_.open(blob.blake3) : CacheResult<std::ifstream>(CacheError{});
    output_.write(make_blob_answer_frame(BlobQuery{
        .blobs = opened ? std::vector<BlobRef>{} : std::vector<BlobRef>{blob}}));
    if (!opened) {
      return;
    }
    std::ifstream& file = opened.value();
    const std::uint64_t chunk_limit = core_.options().frame_limits.max_payload_bytes;
    std::uint64_t offset = 0;
    while (offset < blob.bytes) {
      const std::uint64_t size = std::min(chunk_limit, blob.bytes - offset);
      std::vector<std::byte> chunk(size);
      file.read(reinterpret_cast<char*>(chunk.data()), static_cast<std::streamsize>(size));
      if (static_cast<std::uint64_t>(file.gcount()) != size) {
        throw WorkerError(WorkerErrorCode::io, "blob " + blake3_hex(blob.blake3) +
                                                   " is shorter than the length asked for");
      }
      output_.write(make_blob_chunk_frame(BlobChunk{.blob = blob, .offset = offset},
                                          std::move(chunk)));
      offset += size;
    }
  }

  void release(const std::string& lease_id) {
    core_.ledger().release(session_id_, lease_id);
    core_.slots().release(session_id_, lease_id);
    const std::lock_guard lock(mutex_);
    std::erase_if(leases_, [&](const auto& entry) { return entry.second == lease_id; });
  }

  void write_to_child(const Frame& frame) {
    try {
      child_writer_->write(frame);
    } catch (const ExecError&) {
      // The session process is gone; the relay notices and ends the session.
    }
  }

  void forward_shutdown() {
    {
      const std::lock_guard lock(mutex_);
      ending_ = true;
    }
    if (child_writer_) {
      write_to_child(make_shutdown_frame());
    }
  }

  void ensure_session_process() {
    if (process_) {
      return;
    }
    if (!core_.runtimes().has(hello_.runtime_id)) {
      throw WorkerError(WorkerErrorCode::protocol,
                        "runtime " + blake3_prefixed(hello_.runtime_id) +
                            " is not installed on this worker; send it with RUNTIME_PUT first");
    }
    // Plan §3.2: verified by BLAKE3 before execution, every session.
    core_.runtimes().verify(hello_.runtime_id);
    std::error_code error;
    std::filesystem::create_directories(scratch_, error);
    if (error) {
      throw WorkerError(WorkerErrorCode::io, "cannot create " + scratch_.string());
    }
    process_ = core_.launch(make_session_launch(core_.runtimes().directory_of(hello_.runtime_id),
                                                core_.layout().cas(), scratch_,
                                                core_.layout().models(), session_id_,
                                                hello_.runtime_id));
    core_.session_memory().attach(session_id_, process_->pid);
    child_writer_ = std::make_unique<FdFrameWriter>(process_->fd, core_.options().frame_limits);
    relay_ = std::thread([this, fd = process_->fd] { relay(fd); });
  }

  void relay(int fd) {
    FdFrameReader reader(fd, core_.options().frame_limits);
    try {
      while (std::optional<Frame> frame = reader.read()) {
        if (frame->type == MessageType::result) {
          const TaskResult result = task_result_from_result_frame(*frame);
          std::string lease_id;
          {
            const std::lock_guard lock(mutex_);
            const auto found = leases_.find({result.task_id, result.attempt});
            if (found != leases_.end()) {
              lease_id = found->second;
              leases_.erase(found);
            }
          }
          if (!lease_id.empty()) {
            core_.ledger().release(session_id_, lease_id);
            core_.slots().release(session_id_, lease_id);
          }
        }
        output_.write(*frame);
      }
    } catch (const ExecError&) {
      // Bad bytes from the session process, or the coordinator is gone.
    }
    bool ending = false;
    {
      const std::lock_guard lock(mutex_);
      relay_finished_ = true;
      ending = ending_;
      lost_ = !ending;
      relay_done_.notify_all();
    }
    if (!ending && close_input_) {
      close_input_();
    }
  }

  bool lost() {
    const std::lock_guard lock(mutex_);
    return lost_;
  }

  // This session's WORKING reports; null for a coordinator older than 1.4.
  WorkReports* work_reports() { return work_reports_ ? &*work_reports_ : nullptr; }

  void send_error(std::string_view code, std::string_view message) {
    try {
      output_.write(error_frame(code, message));
    } catch (const ExecError&) {
      // The coordinator is gone; nothing to report to.
    }
  }

  CoordinatorResolver resolve_;
  AgentCore& core_;
  FrameWriter& output_;
  std::string session_id_;
  bool named_coordinator_ = false;
  std::string coordinator_id_;
  std::function<void()> close_input_;
  std::filesystem::path scratch_;
  CasStore cas_;
  CoordinatorHello hello_;
  std::map<BlobRef, BlobMeasure> timings_;
  std::unique_ptr<BlobReceiver> receiver_;
  // The forward this session's own BLOB_PUT chunks feed (RELAY_FORWARD
  // without RELAY_ACCEPT); reset once it finished.
  std::shared_ptr<RelayForward> forward_;
  std::optional<WorkReports> work_reports_;
  // The blobs this session declared (pin()) or is sending (hold());
  // released in finish().
  std::optional<CasPinSet> pins_;
  bool pins_failed_ = false;
  std::optional<SessionProcess> process_;
  std::unique_ptr<FdFrameWriter> child_writer_;
  std::thread relay_;
  std::mutex mutex_;
  std::condition_variable relay_done_;
  bool relay_finished_ = false;
  bool ending_ = false;
  bool lost_ = false;
  bool finished_ = false;
  // (task_id, attempt) -> lease_id of admitted leases.
  std::map<std::pair<std::string, std::uint64_t>, std::string> leases_;
};

}  // namespace

AgentCore::AgentCore(AgentCoreOptions options)
    : options_(std::move(options)),
      ledger_(options_.admission, options_.host.physical_memory_bytes),
      slots_(options_.slot_contention_window, options_.local_load),
      session_memory_(options_.sample_process_memory),
      relays_(options_.relay),
      runtimes_(options_.layout.runtimes()),
      models_(options_.layout.models()),
      cas_([&] {
        create_worker_layout(options_.layout);
        CacheResult<CasStore> store =
            CasStore::at(options_.layout.cas(), CasStoreOptions{.policy = options_.cache_policy});
        if (!store) {
          throw WorkerError(WorkerErrorCode::io, "cannot open the worker cache " +
                                                     options_.layout.cas().string() + ": " +
                                                     store.error().message);
        }
        return std::move(store).value();
      }()) {
  if (!options_.sample_memory) {
    options_.sample_memory = [] { return sample_memory(); };
  }
  if (!options_.launcher) {
    options_.launcher = [](const SessionLaunch& launch) { return spawn_session_process(launch); };
  }
}

void AgentCore::enforce_cache_budget() {
  const std::lock_guard lock(eviction_mutex_);
  for (int attempt = 1; attempt <= kEvictionAttempts; ++attempt) {
    const CacheResult<EvictionReport> report = cas_.evict();
    if (report || report.error().code != CacheErrorCode::busy) {
      return;
    }
    std::this_thread::sleep_for(kEvictionRetryPause);
  }
}

void AgentCore::linger_awake(const std::string& session_id) const {
  if (options_.session_linger.count() <= 0) {
    return;
  }
  // The block owns the assertion; it is released when the block has run.
  auto awake = std::make_shared<const StayAwake>(std::string(kSessionSleepAssertionPrefix) +
                                                 session_id + " (ended)");
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                               std::chrono::duration_cast<std::chrono::nanoseconds>(
                                   options_.session_linger)
                                   .count()),
                 dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
                   (void)awake;
                 });
}

MemorySnapshot AgentCore::memory() const { return options_.sample_memory(); }

SessionProcess AgentCore::launch(const SessionLaunch& launch) const {
  return options_.launcher(launch);
}

WorkerHelloAck AgentCore::describe(const Blake3Digest& requested_runtime,
                                   std::optional<SessionRefusal> refusal) const {
  WorkerHelloAck ack;
  ack.refusal = std::move(refusal);
  ack.host = options_.host;
  ack.memory = memory();
  ack.memory_reserve_bytes = ledger_.reserve_bytes();
  try {
    ack.disk_available_bytes = available_disk_bytes(options_.layout.root);
  } catch (const WorkerError&) {
    ack.disk_available_bytes = 0;
  }
  if (CacheResult<CacheUsage> usage = cas_.usage()) {
    ack.cache_blob_count = usage.value().blob_count;
    ack.cache_total_bytes = usage.value().total_bytes;
  }
  ack.runtime_present = runtimes_.has(requested_runtime);
  ack.runtimes = runtimes_.list();
  ack.model_bundles = models_.list();
  ack.active_sessions = active_sessions.load();
  ack.agent_runtime_id = options_.agent_runtime_id;
  if (options_.service_state) {
    ack.service = options_.service_state();
  }
  ack.worker_id = options_.worker_id;
  if (options_.fleet_state) {
    ack.fleet = options_.fleet_state();
  }
  return ack;
}

std::string_view agent_session_end_name(AgentSessionEnd end) noexcept {
  switch (end) {
    case AgentSessionEnd::refused:
      return "refused";
    case AgentSessionEnd::input_closed:
      return "input_closed";
    case AgentSessionEnd::shutdown:
      return "shutdown";
    case AgentSessionEnd::protocol_error:
      return "protocol_error";
    case AgentSessionEnd::session_process_lost:
      return "session_process_lost";
  }
  return "unknown";
}

namespace {

// Starts the Mac's linger (AgentCore::linger_awake) however a session is
// left, returned from or thrown out of. Declared after the session's
// StayAwake, so the linger starts before those assertions go: a Mac in dark
// wake sleeps the moment it holds none.
struct LingerOnExit {
  const AgentCore& core;
  const std::string& session_id;
  ~LingerOnExit() {
    try {
      core.linger_awake(session_id);
    } catch (...) {
      // Best effort, like the assertions themselves (stay_awake.hpp).
    }
  }
};

}  // namespace

AgentSessionEnd serve_agent_session(AgentCore& core, FrameReader& input, FrameWriter& output,
                                    const std::string& worker_session_id,
                                    const std::function<void()>& close_input,
                                    std::string_view coordinator_id) {
  ++core.active_sessions;
  AgentSessionEnd end = AgentSessionEnd::input_closed;
  {
    const StayAwake awake(std::string(kSessionSleepAssertionPrefix) + worker_session_id);
    const LingerOnExit linger{core, worker_session_id};
    AgentSession session(core, output, worker_session_id, close_input,
                         std::string(coordinator_id));
    end = session.run(input);
    session.finish();
  }
  --core.active_sessions;
  return end;
}

AgentSessionEnd serve_agent_session(AgentCore& core, FrameReader& input, FrameWriter& output,
                                    const std::string& worker_session_id,
                                    const std::function<void()>& close_input,
                                    const CoordinatorResolver& resolve) {
  ++core.active_sessions;
  AgentSessionEnd end = AgentSessionEnd::input_closed;
  {
    const StayAwake awake(std::string(kSessionSleepAssertionPrefix) + worker_session_id);
    const LingerOnExit linger{core, worker_session_id};
    AgentSession session(core, output, worker_session_id, close_input, {}, resolve);
    end = session.run(input);
    session.finish();
  }
  --core.active_sessions;
  return end;
}

}  // namespace svp::exec::worker
