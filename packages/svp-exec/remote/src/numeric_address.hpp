#pragma once

#include <sys/socket.h>

#include <cstdint>
#include <string>

namespace svp::exec::remote::detail {

// An IPv4 literal, or an IPv6 literal with an optional zone (fe80::1%en0),
// at `port`; never a host name. False when `host` is neither.
bool parse_numeric_address(const std::string& host, std::uint16_t port, sockaddr_storage& out);

}  // namespace svp::exec::remote::detail
