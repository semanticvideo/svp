#pragma once

// Worker agents in one process for source relay tests (relay_messages.hpp):
// each an AgentCore whose listener and addresses are stand-ins, sessions over
// socket pairs, and a dialer that connects a forward straight to the other
// agent's relay session (relay_session.hpp) with a stand-in TLS exporter.

#include "svp/exec/fd_frame_io.hpp"
#include "svp/exec/remote/remote_error.hpp"
#include "svp/exec/worker/agent_session.hpp"
#include "svp/exec/worker/coordinator_session.hpp"
#include "svp/exec/worker/pairing_proof.hpp"
#include "svp/exec/worker/relay_messages.hpp"
#include "svp/exec/worker/relay_session.hpp"
#include "svp/exec/worker/source_relays.hpp"
#include "worker_test_support.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace svp::exec::worker::test {

namespace relay_remote = svp::exec::remote;

// Small chunks, so every blob crosses each hop in many of them.
inline constexpr std::uint64_t kChunkBytes = 64 * 1024;
inline constexpr std::uint64_t kBlobBytes = 10 * kChunkBytes + 123;
// Every hop's stall limit here (stall_limits.hpp): long enough for a loaded
// test machine to move every chunk of a healthy chain, short enough for the
// stall tests to wait it out.
inline constexpr std::chrono::milliseconds kTestRelayStallLimit{4'000};

inline CoordinatorHello test_hello() {
  CoordinatorRuntime runtime;
  runtime.runtime_id = blake3_digest(std::string_view("source relay test runtime"));
  return make_coordinator_hello(runtime, fixed_thread_plan(), std::nullopt);
}

// A connection's stand-in TLS exporter: the same bytes on both ends.
inline std::vector<std::byte> exporter_for(int connection) {
  return std::vector<std::byte>(kPairingProofExporterBytes,
                                static_cast<std::byte>(connection & 0xff));
}

class Agents;

// One worker agent: its core, and the relay connections it serves.
struct Agent {
  TemporaryDirectory scratch;
  std::string name;
  std::unique_ptr<AgentCore> core;
  std::mutex mutex;
  std::vector<std::vector<std::string>> key_changes;
  std::atomic<bool> refuse_keys{false};
  std::vector<std::thread> relay_threads;
  std::vector<std::unique_ptr<FrameChannel>> relay_channels;
  std::vector<RelaySessionOutcome> outcomes;

  Agent(std::string agent_name, Agents& agents);
  ~Agent() {
    for (std::thread& thread : relay_threads) {
      thread.join();
    }
  }

  [[nodiscard]] bool holds(const BlobRef& blob) const { return core->cas().has(blob.blake3); }
};

// The agents of one test, reachable by name as a relay endpoint address.
class Agents {
 public:
  Agents() = default;
  Agents(const Agents&) = delete;
  Agents& operator=(const Agents&) = delete;
  // Releases the stalled agents' connections before the agents join them.
  ~Agents() {
    {
      const std::lock_guard lock(stall_mutex_);
      released_ = true;
    }
    stall_released_.notify_all();
  }

  Agent& add(const std::string& name) {
    agents_.push_back(std::make_unique<Agent>(name, *this));
    return *agents_.back();
  }

  // The dialer every agent's forwards use.
  RelayLink dial(const RelayEndpoint& to, const relay_remote::PairingKey&, const FrameLimits&) {
    if (to.addresses.empty()) {
      throw relay_remote::RemoteTransportError(relay_remote::RemoteErrorCode::no_route, "no address");
    }
    Agent* target = nullptr;
    for (const auto& agent : agents_) {
      if (agent->name == to.addresses.front()) {
        target = agent.get();
      }
    }
    if (target == nullptr || unreachable.contains(to.addresses.front())) {
      throw relay_remote::RemoteTransportError(relay_remote::RemoteErrorCode::authentication_failed,
                                         "no such agent: " + to.addresses.front());
    }
    const int connection = ++connections_;
    auto channel = std::make_unique<FrameChannel>();
    FrameChannel* raw = channel.get();
    const bool stalls = stalled.contains(to.addresses.front());
    {
      const std::lock_guard lock(target->mutex);
      target->relay_channels.push_back(std::move(channel));
      target->relay_threads.emplace_back([this, target, raw, connection, stalls] {
        if (stalls) {
          // Takes the connection, then never reads again: a hung worker
          // whose Mac still answers.
          (void)raw->right_reader->read();
          raw->right_writer->write(make_relay_open_answer_frame());
          std::unique_lock lock(stall_mutex_);
          stall_released_.wait(lock, [this] { return released_; });
          return;
        }
        const std::optional<Frame> open = raw->right_reader->read();
        if (!open) {
          return;
        }
        RelaySessionOutcome outcome = serve_relay_session(
            *target->core, *open, *raw->right_reader, *raw->right_writer,
            exporter_for(connection), [raw] { ::shutdown(raw->fds[1], SHUT_RDWR); },
            "relay-" + std::to_string(connection));
        const std::lock_guard lock(target->mutex);
        target->outcomes.push_back(std::move(outcome));
      });
    }
    RelayLink link;
    link.reader = std::make_unique<FdFrameReader>(raw->fds[0]);
    link.writer = std::make_unique<FdFrameWriter>(raw->fds[0]);
    link.cancel = [raw] { ::shutdown(raw->fds[0], SHUT_RDWR); };
    link.exporter = exporter_for(forged_exporter ? connection + 1 : connection);
    return link;
  }

  std::set<std::string> unreachable;
  // Agents that take a relay connection and then stop reading.
  std::set<std::string> stalled;
  bool forged_exporter = false;

 private:
  // Before agents_, so they outlive the agents' threads.
  std::mutex stall_mutex_;
  std::condition_variable stall_released_;
  bool released_ = false;
  std::vector<std::unique_ptr<Agent>> agents_;
  std::atomic<int> connections_{0};
};

inline Agent::Agent(std::string agent_name, Agents& agents)
    : scratch("svp-source-relay"), name(std::move(agent_name)) {
  core = std::make_unique<AgentCore>(AgentCoreOptions{
      .layout = WorkerLayout{.root = scratch.path / "Worker"},
      .host = detect_host_facts(),
      .session_linger = std::chrono::milliseconds{0},
      .relay = SourceRelaysOptions{
          .accept_keys =
              [this](const std::vector<relay_remote::PairingKey>& tickets) -> std::uint16_t {
                if (refuse_keys) {
                  throw std::runtime_error("the port could not be bound (test)");
                }
                std::vector<std::string> ids;
                for (const relay_remote::PairingKey& ticket : tickets) {
                  ids.push_back(ticket.pairing_id);
                }
                const std::lock_guard lock(mutex);
                key_changes.push_back(std::move(ids));
                return 7461;
              },
          .addresses = [this] { return std::vector<std::string>{name}; },
          .dialer = [&agents](const RelayEndpoint& to, const relay_remote::PairingKey& ticket,
                              const FrameLimits& limits) {
            return agents.dial(to, ticket, limits);
          },
          .stall_limit = kTestRelayStallLimit}});
}

// A coordinator session with `agent`, proven as `coordinator` ("" for an
// unproven one).
class Session {
 public:
  Session(Agent& agent, std::string coordinator = "svpw-test-coordinator") {
    static std::atomic<int> sessions{0};
    thread_ = std::thread([this, &agent, coordinator = std::move(coordinator)] {
      end_ = serve_agent_session(*agent.core, *channel_.right_reader, *channel_.right_writer,
                                 agent.name + "-ws-" + std::to_string(++sessions),
                                 [this] { ::shutdown(channel_.fds[1], SHUT_RDWR); }, coordinator);
    });
    client_ = std::make_unique<WorkerSessionClient>(
        *channel_.left_reader, *channel_.left_writer, FrameLimits{.max_payload_bytes = kChunkBytes});
    ack_ = client_->hello(test_hello());
  }
  ~Session() { end(); }
  WorkerSessionClient& client() { return *client_; }
  FrameWriter& writer() { return *channel_.left_writer; }
  // Cuts the coordinator's end, as a StallGuard's cut does.
  void cut_off() { ::shutdown(channel_.fds[0], SHUT_RDWR); }
  const WorkerHelloAck& ack() const { return ack_; }
  void end() {
    if (thread_.joinable()) {
      try {
        client_->shutdown();
      } catch (const std::exception&) {
      }
      thread_.join();
    }
  }

 private:
  FrameChannel channel_;
  std::thread thread_;
  std::unique_ptr<WorkerSessionClient> client_;
  WorkerHelloAck ack_;
  AgentSessionEnd end_ = AgentSessionEnd::protocol_error;
};

struct SourceFile {
  TemporaryDirectory scratch{"svp-source-relay-blob"};
  BlobSource source;

  explicit SourceFile(std::uint64_t bytes, std::uint32_t seed = 7) {
    std::vector<std::byte> data(bytes);
    std::mt19937 random(seed);
    for (std::byte& value : data) {
      value = static_cast<std::byte>(random() & 0xff);
    }
    const std::filesystem::path path = scratch.path / "source.bin";
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(bytes));
    source = BlobSource{.ref = blob_ref_for(data), .file = path};
  }
};

}  // namespace svp::exec::worker::test
