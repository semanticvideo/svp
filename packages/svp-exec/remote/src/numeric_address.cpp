#include "numeric_address.hpp"

#include <arpa/inet.h>
#include <netdb.h>

#include <cstring>

namespace svp::exec::remote::detail {

bool parse_numeric_address(const std::string& host, std::uint16_t port, sockaddr_storage& out) {
  out = {};
  in_addr v4{};
  if (::inet_pton(AF_INET, host.c_str(), &v4) == 1) {
    auto& address = reinterpret_cast<sockaddr_in&>(out);
    address.sin_len = sizeof(sockaddr_in);
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr = v4;
    return true;
  }
  if (host.find(':') == std::string::npos) {
    return false;
  }
  addrinfo hints{};
  hints.ai_family = AF_INET6;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
  addrinfo* found = nullptr;
  if (::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &found) != 0) {
    return false;
  }
  std::memcpy(&out, found->ai_addr, found->ai_addrlen);
  ::freeaddrinfo(found);
  return true;
}

}  // namespace svp::exec::remote::detail
