#pragma once

// A worker's connection to the next worker of a source relay
// (relay_messages.hpp): the ticket's secret is its TLS pre-shared key and
// the other worker's own addresses are its routes (remote_connector.hpp
// KnownEndpoints), so it needs no Bonjour and no peers file.

#include "svp/exec/frame_limits.hpp"
#include "svp/exec/frame_stream.hpp"
#include "svp/exec/remote/pairing_key.hpp"
#include "svp/exec/worker/relay_messages.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <vector>

namespace svp::exec::worker {

struct RelayLink {
  std::unique_ptr<FrameReader> reader;
  std::unique_ptr<FrameWriter> writer;
  // Makes a blocked read or write return; thread-safe.
  std::function<void()> cancel;
  // This connection's TLS exporter for the ticket's proof (pairing_proof.hpp).
  std::vector<std::byte> exporter;
  // Keeps the transport under `reader` and `writer` alive.
  std::shared_ptr<void> transport;
};

// Opens a link to `to` holding `ticket`. Throws RemoteTransportError or
// WorkerError when no route authenticated.
using RelayDialer = std::function<RelayLink(const RelayEndpoint& to,
                                            const svp::exec::remote::PairingKey& ticket,
                                            const FrameLimits& limits)>;

// The dialer over the network: measures every address of `to` and connects
// on the route RoutePolicy prefers, as a coordinator connects to a worker.
[[nodiscard]] RelayLink dial_relay(const RelayEndpoint& to,
                                   const svp::exec::remote::PairingKey& ticket,
                                   const FrameLimits& limits);

}  // namespace svp::exec::worker
