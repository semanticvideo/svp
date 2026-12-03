#pragma once

// The addresses another Mac can reach this one at, for a source relay
// (relay_messages.hpp RelayEndpoint): every IPv4 address, and every IPv6
// address that is not link-local, of each interface that is up and running
// and not loopback, sorted. Link-local IPv6 is left out because its zone
// names an interface of this Mac, which the dialing Mac cannot use; the
// dialing Mac measures the rest and connects on the route it prefers
// (remote_connector.hpp), so no address is chosen here.

#include <string>
#include <vector>

namespace svp::exec::worker {

[[nodiscard]] std::vector<std::string> local_relay_addresses();

}  // namespace svp::exec::worker
