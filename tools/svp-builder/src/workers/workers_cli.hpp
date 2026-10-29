#pragma once

// `svp-builder workers ...` (coordinator side) and `svp-builder worker ...`
// (worker side) commands (plan §3.3, §5, §6). Apple only.
//
//   workers pair <user>@<host> [--system-service] [--models all|none|<ids>]
//                [--ssh-option <opt>]... [--dry-run [--dry-run-dir <dir>]]
//   workers list [--json]
//   workers status [<pairing-id>|<user>@<host>] [--json]
//   workers sync <pairing-id>|<user>@<host> [--models all|none|<ids>]
//   workers unpair <pairing-id>|<user>@<host> [--ssh-option <opt>]... [--forget]
//   workers fleet init [--force]
//   workers fleet token [--coordinator] [--valid-days <n>]
//   workers fleet join <coordinator token>|- [--force]
//   workers fleet pair [--models all|none|<ids>]
//       SSH-free pairing through a fleet (fleet_keys.hpp, fleet_join.hpp).
//
//   worker install --join <worker token>|- [--dry-run [--dry-run-dir <dir>]]
//       Run ON a new worker Mac (asks for its administrator password once,
//       through sudo): installs the LaunchDaemon with the runtime this
//       svp-builder belongs to, and the join credential.
//   worker serve --root <dir> [--memory-reserve-floor-mb <n>] [--port <n>]
//                [--join-port <n>]
//       The launchd entry point (worker_agent.hpp). Listens on TCP 7461
//       (sessions) and 7462 (fleet joins) unless told otherwise.
//   worker --serve-fd <fd> --cas-root <dir> --session-dir <dir>
//          --model-store <dir> --worker-session-id <id> --runtime-id b3:<hex>
//       One session process (session_process.hpp).
//   worker verify-runtime --runtime-dir <dir> [--expect b3:<hex>]
//       Verifies a runtime directory against its manifest; prints its id.
//   worker records --root <dir> --address <ip> [--port <n>] [--join-port <n>]
//       Prints the Bonjour records this worker advertises as peers-file lines
//       (see Worker_Fleet_Setup.md, "Networks without multicast"); read only.

#include "svp/exec/worker/worker_agent.hpp"

#include <CLI/CLI.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace svp::builder::workers {

struct WorkersCliOptions {
  std::string pair_target;
  bool system_service = false;
  std::string models = "all";
  std::vector<std::string> ssh_options;
  bool dry_run = false;
  std::string dry_run_dir;
  std::string worker;
  bool json = false;
  bool forget = false;
  // workers fleet
  bool force = false;
  bool coordinator_token = false;
  std::uint32_t valid_days = 0;
  std::string fleet_token;

  CLI::App* pair = nullptr;
  CLI::App* list = nullptr;
  CLI::App* status = nullptr;
  CLI::App* sync = nullptr;
  CLI::App* unpair = nullptr;
  CLI::App* fleet_init = nullptr;
  CLI::App* fleet_token_command = nullptr;
  CLI::App* fleet_join = nullptr;
  CLI::App* fleet_pair = nullptr;
};

struct WorkerCliOptions {
  int serve_fd = -1;
  std::string cas_root;
  std::string session_dir;
  std::string model_store;
  std::string worker_session_id;
  std::string runtime_id;
  std::string root;
  std::uint64_t memory_reserve_floor_mb = 0;
  std::uint16_t port = svp::exec::worker::kDefaultWorkerSessionPort;
  std::uint16_t join_port = svp::exec::worker::kDefaultWorkerJoinPort;
  std::string runtime_dir;
  std::string expect;
  std::string join_token;
  bool dry_run = false;
  std::string dry_run_dir;
  std::string address;

  CLI::App* worker = nullptr;
  CLI::App* serve = nullptr;
  CLI::App* verify_runtime = nullptr;
  CLI::App* install = nullptr;
  CLI::App* records = nullptr;
};

void register_workers_cli(CLI::App& app, WorkersCliOptions& workers, WorkerCliOptions& worker);

// The exit code of the selected workers/worker command, or nullopt when
// none was selected.
[[nodiscard]] std::optional<int> run_workers_cli(const WorkersCliOptions& workers,
                                                 const WorkerCliOptions& worker);

int run_workers_pair(const WorkersCliOptions& options);
int run_workers_list(const WorkersCliOptions& options);
int run_workers_status(const WorkersCliOptions& options);
int run_workers_sync(const WorkersCliOptions& options);
int run_workers_unpair(const WorkersCliOptions& options);
int run_workers_fleet_init(const WorkersCliOptions& options);
int run_workers_fleet_token(const WorkersCliOptions& options);
int run_workers_fleet_join(const WorkersCliOptions& options);
int run_workers_fleet_pair(const WorkersCliOptions& options);

int run_worker_serve(const WorkerCliOptions& options);
int run_worker_session(const WorkerCliOptions& options);
int run_worker_verify_runtime(const WorkerCliOptions& options);
int run_worker_install(const WorkerCliOptions& options);
int run_worker_records(const WorkerCliOptions& options);

// A token argument, or one line from stdin when it is "-" (keeps the token
// out of the shell history and the process list).
[[nodiscard]] std::string read_token_argument(const std::string& argument);

}  // namespace svp::builder::workers
