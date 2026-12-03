#include "svp/exec/remote/static_peers.hpp"

#include "svp/exec/remote/remote_error.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <sstream>
#include <utility>
#include <vector>

namespace svp::exec::remote {
namespace {

[[noreturn]] void invalid(std::string message) {
  throw RemoteTransportError(RemoteErrorCode::invalid_configuration, std::move(message));
}

bool is_name_character(char character) {
  return (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z') ||
         (character >= '0' && character <= '9') || character == '.' || character == '_' ||
         character == '-';
}

// An IPv4 literal, or an IPv6 literal with an optional zone (fe80::1%en0);
// never a host name. False when `host` is neither.
bool parse_address(const std::string& host, std::uint16_t port, sockaddr_storage& out) {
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

StaticPeer parse_line(std::string_view source, std::size_t line,
                      const std::vector<std::string>& words) {
  const auto fail = [&](const std::string& message) {
    invalid("peers file `" + std::string(source) + "` line " + std::to_string(line) + ": " +
            message);
  };
  StaticPeer peer;
  peer.line = line;
  std::uint16_t port = kDefaultStaticPeerPort;
  bool have_port = false;
  for (std::size_t index = 1; index < words.size(); ++index) {
    const std::string& word = words[index];
    const std::size_t equals = word.find('=');
    if (equals == std::string::npos || equals == 0 || equals + 1 == word.size()) {
      fail("`" + word + "` is not key=value");
    }
    const std::string key = word.substr(0, equals);
    const std::string value = word.substr(equals + 1);
    if (!std::all_of(key.begin(), key.end(), is_name_character)) {
      fail("key `" + key + "` has characters outside [A-Za-z0-9._-]");
    }
    if (key == "port") {
      unsigned number = 0;
      const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
      if (have_port || parsed.ec != std::errc() || parsed.ptr != value.data() + value.size() ||
          number < 1 || number > 65535) {
        fail("port must be given once, as a number from 1 to 65535");
      }
      have_port = true;
      port = static_cast<std::uint16_t>(number);
    } else if (!peer.txt.emplace(key, value).second) {
      fail("`" + key + "` is given twice");
    }
  }
  if (!parse_address(words.front(), port, peer.address)) {
    fail("`" + words.front() + "` is not an IPv4 or IPv6 address (host names are not looked up)");
  }
  // An address line is the address alone, and perhaps its port; anything else
  // must name the worker, so that a mistyped key is not taken for an address.
  if (!peer.txt.empty() && !peer.txt.contains("pairing") && !peer.txt.contains("worker")) {
    fail("name the worker (worker=<id> or pairing=<id>), or give the address alone");
  }
  return peer;
}

std::mutex g_mutex;
std::optional<std::filesystem::path> g_file;

}  // namespace

std::vector<StaticPeer> parse_static_peers(std::string_view text, std::string_view source) {
  std::vector<StaticPeer> peers;
  std::istringstream lines{std::string(text)};
  std::string line;
  for (std::size_t number = 1; std::getline(lines, line); ++number) {
    line.resize(std::min(line.size(), line.find('#')));
    if (!std::all_of(line.begin(), line.end(), [](char c) {
          return c == ' ' || c == '\t' || c == '\r' || (c > ' ' && c < 0x7F);
        })) {
      invalid("peers file `" + std::string(source) + "` line " + std::to_string(number) +
              ": a peers file is ASCII text");
    }
    std::istringstream stream(line);
    std::vector<std::string> words;
    for (std::string word; stream >> word;) {
      words.push_back(word);
    }
    if (words.empty()) {
      continue;
    }
    peers.push_back(parse_line(source, number, words));
  }
  return peers;
}

std::vector<StaticPeer> read_static_peers(const std::filesystem::path& path) {
  // A FIFO or device would block or never end, so only a regular file is
  // read; one any local user may rewrite could point this Mac's workers at
  // other hosts, so it is refused (its owner is not checked: an orchestrator's
  // root-owned file is read by the build account). The checks are made on the
  // descriptor that is read, opened without blocking, so the file cannot be
  // swapped between check and read.
  const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) {
    invalid("cannot read peers file `" + path.string() + "`: " + std::strerror(errno));
  }
  struct Closer {
    int fd;
    ~Closer() { ::close(fd); }
  } const closer{fd};
  struct stat info {};
  if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)) {
    invalid("cannot read peers file `" + path.string() + "`: not a regular file");
  }
  if ((info.st_mode & S_IWOTH) != 0) {
    invalid("peers file `" + path.string() + "` may be written by any user; remove o+w");
  }
  std::string text;
  std::array<char, 65536> buffer{};
  while (text.size() <= kMaxPeersFileBytes) {
    const ssize_t count = ::read(fd, buffer.data(), buffer.size());
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count < 0) {
      invalid("cannot read peers file `" + path.string() + "`: " + std::strerror(errno));
    }
    if (count == 0) {
      break;
    }
    text.append(buffer.data(), static_cast<std::size_t>(count));
  }
  if (text.size() > kMaxPeersFileBytes) {
    invalid("peers file `" + path.string() + "` is larger than " +
            std::to_string(kMaxPeersFileBytes) + " bytes");
  }
  return parse_static_peers(text, path.string());
}

void set_peers_file(std::optional<std::filesystem::path> path) {
  if (path) {
    (void)read_static_peers(*path);
  }
  const std::lock_guard lock(g_mutex);
  g_file = std::move(path);
}

std::optional<std::filesystem::path> peers_file() {
  const std::lock_guard lock(g_mutex);
  return g_file;
}

}  // namespace svp::exec::remote
