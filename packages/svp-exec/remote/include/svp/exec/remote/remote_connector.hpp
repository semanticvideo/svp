#pragma once

#include "svp/exec/remote/pairing_key.hpp"
#include "svp/exec/remote/remote_stream.hpp"
#include "svp/exec/remote/route_policy.hpp"
#include "svp/exec/remote/transport_policy.hpp"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace svp::exec::remote {

// What a coordinator remembers about address lines in a peers file
// (static_peers.hpp). Every member may be empty; all are ignored without a peers
// file. They are called from connect() on any thread, so they must be
// thread-safe.
struct PeerAddressMemory {
  // Where this pairing last answered (RouteCandidate::address), "" if never. A
  // line with that address is tried together with the record lines.
  std::function<std::string()> last;
  // Where other pairings last answered; address lines there are tried after
  // the others.
  std::function<std::set<std::string>()> others;
  // Called after a connect through the file when the address that answered
  // differs from `last`.
  std::function<void(const std::string&)> learned;
};

// A peer's own addresses, given instead of finding it (a worker's source
// relay to another worker, worker/relay_messages.hpp): IPv4 or IPv6
// literals, all at `port`.
struct KnownEndpoints {
  std::vector<std::string> addresses;
  std::uint16_t port = 0;
};

struct RemoteConnectorOptions {
  PairingKey pairing;
  // The worker's id when known (learned from HELLO_ACK): discovery then
  // looks for its own instance (TXT kWorkerTxtKey), and still accepts an
  // instance advertising the pairing id (a worker that predates worker ids).
  // Empty: by pairing id only.
  std::string worker_id;
  RoutePolicy routes{};
  TransportPolicy transport{};
  PeerAddressMemory addresses;
  // Set: these addresses are the only routes, measured together like one
  // round of a peers file; nothing is browsed, no peers file is read, and
  // `worker_id` and `addresses` are unused. A TLS failure there is
  // authentication_failed, as for a worker found by name.
  std::optional<KnownEndpoints> endpoints;
};

// A Bonjour service that advertises the pairing, with the routes to it.
struct DiscoveredWorker {
  std::string service_name;
  std::vector<RouteCandidate> candidates;
};

// A worker service and its TXT entries (browse_advertised_services).
struct AdvertisedService {
  std::string service_name;
  std::map<std::string, std::string> txt;
};

// Every kWorkerServiceType service whose TXT record has `key`=`value`, however
// many: browsing ends once policy.discovery_settle passes without a new one,
// or at policy.discovery_timeout. Unlike RemoteConnector, nothing is resolved
// or connected. With a peers file in use (static_peers.hpp) the file's
// lines that carry `key`=`value` are returned instead, and nothing is
// browsed. Throws RemoteTransportError(worker_not_found) when browsing
// fails.
[[nodiscard]] std::vector<AdvertisedService> browse_advertised_services(
    std::string_view key, std::string_view value, const RoutePolicy& policy = {});

struct RemoteConnection {
  std::unique_ptr<RemoteStream> stream;
  RouteChoice route;
};

// The coordinator side of the transport (plan §3.4): finds a worker by
// pairing id through Bonjour, never by host name or address (unless a peers
// file is in use, static_peers.hpp: its lines then stand in for the Bonjour
// records, and no Bonjour call is made); resolves the
// service to its addresses on every interface it answered on; measures every
// route at once with an authenticated throughput probe (route_policy.hpp);
// and opens the session connection on the route RoutePolicy prefers. With
// options.endpoints, it measures and connects to those addresses instead of
// finding the peer. Dialing out needs macOS Local Network access (plan §3.3,
// Apple TN3179): a command-line tool run from Terminal or SSH, root, and a
// launchd daemon running as a role account (an `_`-prefixed system user) have
// it; a launchd job running as a person's account does not, unless the Mac's
// local network site setting covers the address (Worker_Fleet_Setup.md,
// "Local network access").
class RemoteConnector {
 public:
  explicit RemoteConnector(RemoteConnectorOptions options);
  ~RemoteConnector();
  RemoteConnector(const RemoteConnector&) = delete;
  RemoteConnector& operator=(const RemoteConnector&) = delete;

  // Every service advertising the pairing, with each address it resolved to
  // on each interface the route policy allows. Throws RemoteTransportError
  // (worker_not_found, cancelled).
  [[nodiscard]] std::vector<DiscoveredWorker> discover();

  // Discovers the pairing, measures its routes, and returns an authenticated
  // session connection (kSessionAlpn) over the preferred route. Throws
  // RemoteTransportError: worker_not_found; no_route when no route
  // authenticated; authentication_failed when a route failed TLS (the peer
  // does not hold this secret), unless every such route came from an address
  // line of a peers file, which is no_route: some other peer answered there
  // (static_peers.hpp); cancelled.
  [[nodiscard]] RemoteConnection connect();

  // Makes a discover() or connect() in progress, and every later call,
  // throw RemoteTransportError(cancelled). Thread-safe.
  void cancel();

  struct State;

 private:
  std::shared_ptr<State> state_;
};

}  // namespace svp::exec::remote
