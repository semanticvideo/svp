#pragma once

#include <sys/socket.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace svp::exec::remote {

// A peers file stands in for Bonjour on a network that carries no multicast.
// While one is set, coordinators read their workers' addresses from it and
// make no Bonjour call. A line is a hint, like an mDNS answer: only the
// pairing secret decides whether the peer at that address is the worker.
// Format and semantics: docs/macos/Worker_Fleet_Setup.md, "Networks without
// multicast".
//
//   <ip address> [port=<n>] pairing=<id> | worker=<id> [<key>=<value> ...]
//   <ip address> [port=<n>]
//
// The key=value entries of a record line are the TXT entries the worker's
// Bonjour record carries, and a line is matched as that record would be. An
// address line (the address and perhaps a port) names nobody: "a paired
// worker may be here". Connections to a paired worker try it when no record
// line answers, and the coordinator remembers which pairing answered at which
// address (RemoteConnectorOptions::addresses); fleet joins ignore it.

// A worker service listens here unless told otherwise (worker_agent.hpp).
inline constexpr std::uint16_t kDefaultStaticPeerPort = 7461;

struct StaticPeer {
  sockaddr_storage address{};
  std::map<std::string, std::string> txt;
  // 1-based line in the file.
  std::size_t line = 0;

  // A record line names its worker (a pairing or worker entry); an address
  // line carries nothing but its address.
  [[nodiscard]] bool is_address_line() const { return txt.empty(); }
};

// Throws RemoteTransportError(invalid_configuration) naming the line and the
// problem; `source` names the file in the message.
[[nodiscard]] std::vector<StaticPeer> parse_static_peers(std::string_view text,
                                                         std::string_view source);

// Throws RemoteTransportError(invalid_configuration) when the file cannot be
// read or does not parse.
[[nodiscard]] std::vector<StaticPeer> read_static_peers(const std::filesystem::path& path);

// Uses `path` (nullopt: Bonjour, the default) for every connector and
// browse_advertised_services in this process. The file is read now, so a bad
// one throws here, and again at every lookup, which fails if the file has
// become unreadable; it never falls back to Bonjour.
void set_peers_file(std::optional<std::filesystem::path> path);

[[nodiscard]] std::optional<std::filesystem::path> peers_file();

}  // namespace svp::exec::remote
