#include "svp/exec/remote/remote_connector.hpp"

#include "bonjour_browser.hpp"
#include "interface_link_rate.hpp"
#include "numeric_address.hpp"
#include "nw_stream.hpp"
#include "route_measurement.hpp"
#include "service_resolver.hpp"
#include "svp/exec/remote/remote_error.hpp"
#include "svp/exec/remote/static_peers.hpp"
#include "svp/exec/remote/transport_policy.hpp"
#include "tls_psk_parameters.hpp"
#include "wait_signal.hpp"

#include <netinet/in.h>

#include <algorithm>
#include <chrono>
#include <optional>
#include <set>
#include <utility>

namespace svp::exec::remote {

using detail::NwRef;
using detail::NwStream;

struct RemoteConnector::State {
  RemoteConnectorOptions options;
  std::shared_ptr<detail::WaitSignal> signal = std::make_shared<detail::WaitSignal>();
};

namespace {

// One resolved address of one discovered service on one interface.
struct Candidate {
  std::string service_name;
  detail::RouteTarget target;
  // Found by a record naming the worker (or Bonjour), not by an address line:
  // a TLS failure there is a worker that does not hold the secret, and here it
  // is only some other peer.
  bool named = true;
};

// Resolves every (service, interface) the policy allows to addresses; every
// address becomes a candidate pinned to its interface.
std::vector<Candidate> resolve_candidates(const std::vector<detail::DiscoveredService>& services,
                                          const RoutePolicy& policy,
                                          const std::shared_ptr<detail::WaitSignal>& signal) {
  struct Slot {
    const detail::DiscoveredService* service;
    NwRef<nw_interface_t> interface;
    RouteCandidate route;
  };
  std::vector<Slot> slots;
  std::vector<detail::ServiceOnInterface> requests;
  for (const detail::DiscoveredService& service : services) {
    const detail::ServiceOnInterface base{
        .name = service.name, .type = service.type, .domain = service.domain};
    if (service.interfaces.empty()) {
      // Discovery reported no interface; let the system choose one.
      slots.push_back(Slot{.service = &service, .interface = {}, .route = {}});
      requests.push_back(base);
      continue;
    }
    for (const NwRef<nw_interface_t>& interface : service.interfaces) {
      RouteCandidate route{.interface_name = nw_interface_get_name(interface.get()),
                           .medium = detail::route_medium_of(interface.get())};
      if (!route_tier(policy, route.medium)) {
        continue;
      }
      route.link_rate_bps = detail::interface_link_rate_bps(route.interface_name);
      detail::ServiceOnInterface request = base;
      request.interface_index = nw_interface_get_index(interface.get());
      slots.push_back(Slot{.service = &service, .interface = interface, .route = std::move(route)});
      requests.push_back(std::move(request));
    }
  }
  const std::vector<std::vector<detail::ResolvedAddress>> resolved = detail::resolve_services(
      requests, policy.discovery_timeout, policy.discovery_settle, signal);
  std::vector<Candidate> candidates;
  // One endpoint (interface, address, port) is measured once, however many
  // instances resolve to it (a worker's own and its per-pairing instances
  // share one port).
  std::set<std::pair<std::string, std::string>> seen;
  for (std::size_t index = 0; index < slots.size(); ++index) {
    for (const detail::ResolvedAddress& address : resolved[index]) {
      // "?" is an address getnameinfo could not print: never merged.
      if (address.text != "?" &&
          !seen.insert({slots[index].route.interface_name, address.text}).second) {
        continue;
      }
      Candidate candidate{.service_name = slots[index].service->name,
                          .target = {.interface = slots[index].interface,
                                     .address = address.address,
                                     .route = slots[index].route}};
      candidate.target.route.address = address.text;
      candidates.push_back(std::move(candidate));
    }
  }
  return candidates;
}

void throw_if_cancelled(RemoteConnector::State& state) {
  const std::lock_guard lock(state.signal->mutex);
  if (state.signal->cancelled) {
    throw RemoteTransportError(RemoteErrorCode::cancelled, "connector was cancelled");
  }
}

// Whether a peers file line can answer for the pairing, as the Bonjour record
// it stands in for would (browse_for_pairing, browse_for_worker).
bool peer_may_serve(const StaticPeer& peer, std::string_view worker_id,
                    std::string_view pairing_id) {
  const auto by_pairing = peer.txt.find(std::string(kPairingTxtKey));
  if (by_pairing != peer.txt.end()) {
    return by_pairing->second == pairing_id;
  }
  const auto by_worker = peer.txt.find(std::string(kWorkerTxtKey));
  return !worker_id.empty() && by_worker != peer.txt.end() && by_worker->second == worker_id;
}

std::string peer_name(const StaticPeer& peer) {
  return "peers file line " + std::to_string(peer.line);
}

// A peers file address has no interface, so its route is classified by the
// address: a worker on this Mac is the loopback tier, any other the tier of
// `other` (the system picks the interface).
RouteMedium address_medium(const sockaddr_storage& address) {
  if (address.ss_family == AF_INET) {
    const auto& v4 = reinterpret_cast<const sockaddr_in&>(address);
    return (ntohl(v4.sin_addr.s_addr) >> 24U) == 127U ? RouteMedium::loopback
                                                      : RouteMedium::other;
  }
  const auto& v6 = reinterpret_cast<const sockaddr_in6&>(address);
  return IN6_IS_ADDR_LOOPBACK(&v6.sin6_addr) ? RouteMedium::loopback : RouteMedium::other;
}

// What Bonjour would have delivered: options.endpoints when given
// (endpoint_rounds), else from the peers file when one is set
// (static_peers.hpp), else nullopt. From the file: rounds of candidates to measure in order,
// none of them empty, and the address this pairing last answered at. The file
// is read on every call.
//   1. the record lines that answer for the pairing, and the address line at
//      the address this pairing last answered from (options.addresses.last);
//   2. the other address lines, those no other pairing last answered from
//      (options.addresses.others) first;
//   3. the address lines another pairing last answered from.
// Nothing outside the file is ever dialed. Throws
// RemoteTransportError(worker_not_found) when no line can answer for the
// pairing, (invalid_configuration) when a file cannot be read.
struct StaticRounds {
  std::vector<std::vector<Candidate>> rounds;
  std::string last_address;
};

// options.endpoints as one round: every address that parses and that the
// route policy allows, each a candidate that names the peer. Throws
// RemoteTransportError(invalid_configuration) when an address is not a
// literal, (no_route) when the policy allows none.
StaticRounds endpoint_rounds(RemoteConnector::State& state) {
  throw_if_cancelled(state);
  const RemoteConnectorOptions& options = state.options;
  std::vector<Candidate> round;
  std::set<std::string> seen;
  for (const std::string& address : options.endpoints->addresses) {
    sockaddr_storage parsed{};
    if (!detail::parse_numeric_address(address, options.endpoints->port, parsed)) {
      throw RemoteTransportError(RemoteErrorCode::invalid_configuration,
                                 "endpoint `" + address + "` is not an address literal");
    }
    const RouteMedium medium = address_medium(parsed);
    std::string text = detail::numeric_text(parsed);
    if (!route_tier(options.routes, medium) || !seen.insert(text).second) {
      continue;
    }
    round.push_back(Candidate{.service_name = "endpoint " + text,
                              .target = {.address = parsed,
                                         .route = {.address = std::move(text),
                                                   .medium = medium,
                                                   .static_peer = true}},
                              .named = true});
  }
  if (round.empty()) {
    throw RemoteTransportError(RemoteErrorCode::no_route,
                               "no endpoint given for `" + options.pairing.pairing_id +
                                   "` is on a route the policy allows");
  }
  StaticRounds rounds;
  rounds.rounds.push_back(std::move(round));
  return rounds;
}

std::optional<StaticRounds> static_rounds(RemoteConnector::State& state) {
  if (state.options.endpoints) {
    return endpoint_rounds(state);
  }
  const std::optional<std::filesystem::path> file = peers_file();
  if (!file) {
    return std::nullopt;
  }
  throw_if_cancelled(state);
  const RemoteConnectorOptions& options = state.options;
  const std::string hint = options.addresses.last ? options.addresses.last() : std::string();
  const std::set<std::string> others =
      options.addresses.others ? options.addresses.others() : std::set<std::string>();
  const std::vector<StaticPeer> peers = read_static_peers(*file);

  std::vector<Candidate> hinted;
  std::vector<Candidate> unclaimed;
  std::vector<Candidate> claimed;
  // One endpoint is measured once, whichever lines give it.
  std::set<std::string> seen;
  const auto add = [&](std::vector<Candidate>& round, const StaticPeer& peer, RouteMedium medium) {
    std::string text = detail::numeric_text(peer.address);
    if (!seen.insert(text).second) {
      return;
    }
    round.push_back(Candidate{.service_name = peer_name(peer),
                              .target = {.address = peer.address,
                                         .route = {.address = std::move(text),
                                                   .medium = medium,
                                                   .static_peer = true}},
                              .named = !peer.is_address_line()});
  };
  // Record lines first, so a line that names its worker is not taken for an
  // address line at the same address.
  for (const StaticPeer& peer : peers) {
    const RouteMedium medium = address_medium(peer.address);
    if (peer_may_serve(peer, options.worker_id, options.pairing.pairing_id) &&
        route_tier(options.routes, medium)) {
      add(hinted, peer, medium);
    }
  }
  for (const StaticPeer& peer : peers) {
    const RouteMedium medium = address_medium(peer.address);
    if (!peer.is_address_line() || !route_tier(options.routes, medium)) {
      continue;
    }
    const std::string text = detail::numeric_text(peer.address);
    if (!hint.empty() && text == hint) {
      add(hinted, peer, medium);
    } else {
      add(others.contains(text) ? claimed : unclaimed, peer, medium);
    }
  }
  std::vector<std::vector<Candidate>> rounds;
  for (std::vector<Candidate>* round : {&hinted, &unclaimed, &claimed}) {
    if (!round->empty()) {
      rounds.push_back(std::move(*round));
    }
  }
  if (rounds.empty()) {
    throw RemoteTransportError(RemoteErrorCode::worker_not_found,
                               "no line of peers file `" + file->string() +
                                   "` can answer for pairing `" + options.pairing.pairing_id +
                                   "`");
  }
  return StaticRounds{.rounds = std::move(rounds), .last_address = hint};
}

std::vector<detail::DiscoveredService> browse(RemoteConnector::State& state) {
  throw_if_cancelled(state);
  std::vector<detail::DiscoveredService> services =
      state.options.worker_id.empty()
          ? detail::browse_for_pairing(state.options.pairing.pairing_id, state.options.routes,
                                       state.signal)
          : detail::browse_for_worker(state.options.worker_id, state.options.pairing.pairing_id,
                                      state.options.routes, state.signal);
  if (services.empty()) {
    throw RemoteTransportError(RemoteErrorCode::worker_not_found,
                               "no worker advertised pairing `" +
                                   state.options.pairing.pairing_id + "` within " +
                                   std::to_string(state.options.routes.discovery_timeout.count()) +
                                   " ms");
  }
  return services;
}

}  // namespace

std::vector<AdvertisedService> browse_advertised_services(std::string_view key,
                                                          std::string_view value,
                                                          const RoutePolicy& policy) {
  validate_route_policy(policy);
  std::vector<AdvertisedService> services;
  if (const std::optional<std::filesystem::path> file = peers_file()) {
    // The lines that carry the entry, as the records Bonjour would deliver;
    // an address line carries none.
    for (StaticPeer& peer : read_static_peers(*file)) {
      const auto found = peer.txt.find(std::string(key));
      if (found != peer.txt.end() && found->second == value) {
        services.push_back(AdvertisedService{.service_name = peer_name(peer),
                                             .txt = std::move(peer.txt)});
      }
    }
    return services;
  }
  const auto signal = std::make_shared<detail::WaitSignal>();
  for (detail::DiscoveredService& service : detail::browse_for_txt(key, value, policy, signal)) {
    services.push_back(AdvertisedService{.service_name = std::move(service.name),
                                         .txt = std::move(service.txt)});
  }
  return services;
}

RemoteConnector::RemoteConnector(RemoteConnectorOptions options)
    : state_(std::make_shared<State>()) {
  validate_pairing_key(options.pairing);
  validate_route_policy(options.routes);
  validate_transport_policy(options.transport);
  state_->options = std::move(options);
}

RemoteConnector::~RemoteConnector() = default;

void RemoteConnector::cancel() { state_->signal->cancel(); }

std::vector<DiscoveredWorker> RemoteConnector::discover() {
  if (std::optional<StaticRounds> fixed = static_rounds(*state_)) {
    // Every line that may answer, one "service" per line.
    std::vector<DiscoveredWorker> workers;
    for (std::vector<Candidate>& round : fixed->rounds) {
      for (Candidate& candidate : round) {
        DiscoveredWorker worker{.service_name = candidate.service_name, .candidates = {}};
        worker.candidates.push_back(std::move(candidate.target.route));
        workers.push_back(std::move(worker));
      }
    }
    return workers;
  }
  const std::vector<detail::DiscoveredService> services = browse(*state_);
  std::vector<DiscoveredWorker> workers;
  for (const detail::DiscoveredService& service : services) {
    workers.push_back(DiscoveredWorker{.service_name = service.name, .candidates = {}});
  }
  for (Candidate& candidate :
       resolve_candidates(services, state_->options.routes, state_->signal)) {
    for (DiscoveredWorker& worker : workers) {
      if (worker.service_name == candidate.service_name) {
        worker.candidates.push_back(std::move(candidate.target.route));
      }
    }
  }
  return workers;
}

RemoteConnection RemoteConnector::connect() {
  const RemoteConnectorOptions& options = state_->options;
  const std::shared_ptr<detail::WaitSignal> signal = state_->signal;
  // Bonjour gives one round. A peers file gives its rounds in order
  // (static_rounds): the next is measured only while no route of the earlier
  // ones authenticated, so a connect with a known address is one handshake.
  std::vector<std::vector<Candidate>> rounds;
  std::string last_address;
  bool from_file = false;
  if (std::optional<StaticRounds> fixed = static_rounds(*state_)) {
    rounds = std::move(fixed->rounds);
    last_address = std::move(fixed->last_address);
    from_file = !options.endpoints;
  } else {
    rounds.push_back(resolve_candidates(browse(*state_), options.routes, signal));
    if (rounds.back().empty()) {
      throw RemoteTransportError(RemoteErrorCode::no_route,
                                 "pairing `" + options.pairing.pairing_id +
                                     "` resolved to no address on an interface the route "
                                     "policy allows");
    }
  }

  const Candidate* won = nullptr;
  detail::RouteMeasurement measurement;
  const auto measure = [&](const std::vector<Candidate>& candidates) {
    std::vector<detail::RouteTarget> targets;
    for (const Candidate& candidate : candidates) {
      targets.push_back(candidate.target);
    }
    return detail::measure_routes(targets, options.pairing, options.transport, options.routes,
                                  signal);
  };
  const auto all_timed_out = [](const detail::RouteMeasurement& result) {
    return !result.winner && !result.probes.empty() &&
           std::all_of(result.probes.begin(), result.probes.end(),
                       [](const RouteProbe& probe) { return probe.handshake_timed_out; });
  };
  // A sleeping worker is found but answers no handshake until the attempts
  // wake it (route_policy.hpp wake_window). Every round is measured once
  // first, so that a first round that only timed out (a remembered address
  // that is vacant now) does not hold up the others; then, while the first
  // round is all that timed out and the window has not passed, it is measured
  // again.
  const auto first_measurement = std::chrono::steady_clock::now();
  // The failure reported is each measured round's latest measurement, so a
  // round measured again while waking reports how its last attempt failed.
  std::vector<detail::RouteMeasurement> latest;
  bool waking = false;
  for (std::size_t index = 0; index < rounds.size() && !won; ++index) {
    const std::vector<Candidate>& candidates = rounds[index];
    measurement = measure(candidates);
    if (measurement.winner) {
      won = &candidates[*measurement.winner];
      break;
    }
    if (index == 0) {
      waking = all_timed_out(measurement);
    }
    latest.push_back(measurement);
  }
  while (!won && waking &&
         std::chrono::steady_clock::now() - first_measurement < options.routes.wake_window) {
    measurement = measure(rounds.front());
    if (measurement.winner) {
      won = &rounds.front()[*measurement.winner];
    } else {
      waking = all_timed_out(measurement);
      latest.front() = measurement;
    }
  }
  if (!won) {
    std::string reasons;
    // A TLS failure from a line that names the worker means that worker does
    // not hold the secret; from an address line it is some other peer, which
    // is expected and retryable.
    bool named_tls_failure = false;
    for (std::size_t index = 0; index < latest.size(); ++index) {
      const std::vector<RouteProbe>& probes = latest[index].probes;
      for (std::size_t probe_index = 0; probe_index < probes.size(); ++probe_index) {
        const RouteProbe& probe = probes[probe_index];
        reasons += (reasons.empty() ? "" : "; ") +
                   (probe.candidate.interface_name.empty() ? std::string("any interface")
                                                           : probe.candidate.interface_name) +
                   " " + probe.candidate.address + ": " + probe.failure;
        named_tls_failure = named_tls_failure ||
                            (probe.failed_in_tls && rounds[index].at(probe_index).named);
      }
    }
    throw RemoteTransportError(named_tls_failure ? RemoteErrorCode::authentication_failed
                                                 : RemoteErrorCode::no_route,
                               "pairing `" + options.pairing.pairing_id + "`: " + reasons);
  }

  // The session gets its own connection on the chosen route.
  const Candidate& chosen = *won;
  auto stream = std::make_unique<NwStream>(
      detail::make_pinned_connection(chosen.target, options.pairing, options.transport,
                                     kSessionAlpn),
      [signal] { signal->notify(); });
  stream->start();
  const auto deadline = std::chrono::steady_clock::now() + options.transport.handshake_timeout;
  bool cancelled = false;
  {
    std::unique_lock lock(signal->mutex);
    signal->changed.wait_until(lock, deadline, [&] {
      return signal->cancelled || stream->phase() != detail::StreamPhase::connecting;
    });
    cancelled = signal->cancelled;
  }
  if (cancelled) {
    stream->cancel();
    throw RemoteTransportError(RemoteErrorCode::cancelled, "connect was cancelled");
  }
  const bool ready = stream->phase() == detail::StreamPhase::ready;
  const TlsSession tls = stream->tls_session();
  if (!ready || !detail::is_expected_tls_session(tls) || tls.application_protocol != kSessionAlpn) {
    stream->cancel();
    throw RemoteTransportError(
        stream->failed_in_tls() && chosen.named ? RemoteErrorCode::authentication_failed
                                                : RemoteErrorCode::no_route,
        "session connection over " + chosen.target.route.interface_name + " " +
            chosen.target.route.address + " failed: " +
            (ready ? "unexpected TLS session" : stream->failure()));
  }
  // The worker answered here: remember it for the next connect.
  if (from_file && options.addresses.learned && chosen.target.route.address != last_address) {
    options.addresses.learned(chosen.target.route.address);
  }
  RemoteConnection connection;
  connection.route = RouteChoice{.service_name = chosen.service_name,
                                 .route = chosen.target.route,
                                 .handshake = stream->handshake_time(),
                                 .probes = std::move(measurement.probes)};
  connection.stream = std::move(stream);
  return connection;
}

}  // namespace svp::exec::remote
