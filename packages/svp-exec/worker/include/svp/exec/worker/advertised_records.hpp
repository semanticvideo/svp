#pragma once

// The Bonjour records a worker publishes, built in one place so that the
// advertisers (pairings_server.hpp, worker_agent.cpp) and `svp-builder
// worker records` cannot disagree. A record is one
// ServiceAdvertisement: the instance name, the port, and the TXT entries.
// None carries key material: pairing ids, worker ids, join ids, the fleet id
// and the join TXT value are what any Mac on the network can already read.

#include "svp/exec/remote/service_advertiser.hpp"
#include "svp/exec/worker/fleet_store.hpp"
#include "svp/exec/worker/worker_layout.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace svp::exec::worker {

// The worker's own instance: worker=<worker id>. `name` empty: this Mac's
// computer name.
[[nodiscard]] svp::exec::remote::ServiceAdvertisement worker_advertisement(
    std::string_view name, std::string_view worker_id, std::uint16_t port);

// One pairing's instance for coordinators that predate worker ids.
[[nodiscard]] svp::exec::remote::ServiceAdvertisement pairing_advertisement(
    std::string_view pairing_id, std::string_view worker_id, std::uint16_t port);

// The join listener's instance, named after the credential's join id.
[[nodiscard]] svp::exec::remote::ServiceAdvertisement join_advertisement(
    const WorkerJoinCredential& credential, std::string_view worker_id, std::uint16_t port);

// What an agent serving `layout` on these ports advertises besides the
// per-pairing instances: the worker's own instance, then the join instance
// when the root holds a join credential. Read only, so it works for any
// user who can read the root. Throws WorkerError(configuration) when the
// root has no worker id (the agent never ran) or its join credential still
// awaits the agent's migration to worker keys (a join id not yet known).
[[nodiscard]] std::vector<svp::exec::remote::ServiceAdvertisement> current_advertisements(
    const WorkerLayout& layout, std::uint16_t session_port, std::uint16_t join_port);

// The record as a peers-file line (static_peers.hpp):
//   <address> port=<port> <key>=<value>...
// with the TXT keys in sorted order.
[[nodiscard]] std::string advertisement_line(std::string_view address,
                                             const svp::exec::remote::ServiceAdvertisement& record);

}  // namespace svp::exec::worker
