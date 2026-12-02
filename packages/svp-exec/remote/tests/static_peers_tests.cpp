// Static peers (static_peers.hpp): the peers file parser, the connector taking
// its candidates from the file instead of Bonjour, and loopback connections
// to listeners that advertise nothing, so these run where mDNS is blocked.

#include "exec_test_support.hpp"
#include "network_test_support.hpp"
#include "pairing_test_support.hpp"
#include "storage_test_support.hpp"
#include "svp/exec/frame_stream.hpp"
#include "svp/exec/remote/remote_connector.hpp"
#include "svp/exec/remote/remote_error.hpp"
#include "svp/exec/remote/remote_listener.hpp"
#include "svp/exec/remote/static_peers.hpp"
#include "svp/exec/remote/transport_policy.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace svp::exec;
using namespace svp::exec::remote;
using svp::exec::test::expect;
using svp::exec::test::expect_equal;
using svp::exec::test::free_tcp_port;
using svp::exec::test::run_tests;
using svp::exec::test::TemporaryDirectory;
namespace pairing = svp::exec::remote::test;
namespace fs = std::filesystem;

// Discovery bound far above what a static lookup takes; Bonjour would use all
// of it for a pairing nobody advertises, so staying under kStaticLookupLimit
// shows that no browse ran.
constexpr std::chrono::milliseconds kBonjourBound{30'000};
constexpr std::chrono::milliseconds kStaticLookupLimit{5'000};

// The peers file of one test, in use for the test's lifetime; Bonjour is the
// default again afterwards.
struct PeersFile {
  TemporaryDirectory directory{"svp-static-peers"};
  fs::path path = directory.path / "peers";

  PeersFile() = default;
  ~PeersFile() { set_peers_file(std::nullopt); }
  PeersFile(const PeersFile&) = delete;
  PeersFile& operator=(const PeersFile&) = delete;

  // Replaces the file atomically, as writers are asked to.
  void write(const std::string& text) const {
    const fs::path staged = directory.path / "peers.new";
    std::ofstream(staged, std::ios::binary) << text;
    // Not writable by others whatever the umask: such a file is refused.
    fs::permissions(staged, fs::perms::owner_read | fs::perms::owner_write |
                                fs::perms::group_read | fs::perms::others_read);
    fs::rename(staged, path);
  }
  void use() const { set_peers_file(path); }
};

template <typename Function>
void expect_remote_error(RemoteErrorCode expected, Function&& function, std::string_view what) {
  try {
    function();
  } catch (const RemoteTransportError& error) {
    expect(error.code() == expected, std::string(what) + ": expected " +
                                         std::string(remote_error_code_name(expected)) +
                                         ", got " + error.what());
    return;
  }
  throw std::runtime_error(std::string(what) + ": no RemoteTransportError");
}

// The error text of parsing `text`; fails the test when it parses.
std::string parse_error(const std::string& text) {
  try {
    (void)parse_static_peers(text, "peers");
  } catch (const RemoteTransportError& error) {
    expect(error.code() == RemoteErrorCode::invalid_configuration,
           "a parse error is invalid_configuration");
    return error.what();
  }
  throw std::runtime_error("parsed without error: " + text);
}

void expect_parse_error(const std::string& text, std::string_view line_text,
                        std::string_view fragment) {
  const std::string message = parse_error(text);
  expect(message.find("line " + std::string(line_text) + ":") != std::string::npos,
         "error names line " + std::string(line_text) + ": " + message);
  expect(message.find(fragment) != std::string::npos,
         "error says `" + std::string(fragment) + "`: " + message);
}

void echo_frames(RemoteStream& stream, const RemoteSessionInfo&) {
  StreamFrameReader reader(stream);
  StreamFrameWriter writer(stream);
  while (auto frame = reader.read()) {
    writer.write(*frame);
  }
}

// A listener that advertises nothing; only a peers file leads to it.
RemoteListenerOptions quiet_options(const PairingKey& key) {
  RemoteListenerOptions options;
  options.pairing = key;
  options.advertise = false;
  return options;
}

std::string loopback_line(std::uint16_t port, std::string_view txt) {
  return "127.0.0.1 port=" + std::to_string(port) + " " + std::string(txt) + "\n";
}

RoutePolicy slow_bonjour_policy() {
  RoutePolicy policy;
  policy.discovery_timeout = kBonjourBound;
  return policy;
}


void test_parser_accepts_the_documented_format() {
  const std::string text =
      "# the pool\n"
      "\n"
      "192.168.50.11 worker=wk_1\n"
      "  192.168.50.12\tport=7462   pairing=cp_ab12 worker=wk_9f  # trailing comment\r\n"
      "fe80::1%lo0 port=7462 pairing=jn_77 fleet=fl_3 join=token.abc\n"
      "::1 pairing=a#b";  // no final newline; `#` starts a comment anywhere
  const std::vector<StaticPeer> peers = parse_static_peers(text, "peers");
  expect(peers.size() == 4, "four peers");
  expect(peers[0].line == 3 && peers[0].txt.size() == 1, "line number and TXT");
  const auto& v4 = reinterpret_cast<const sockaddr_in&>(peers[0].address);
  expect(v4.sin_family == AF_INET && ntohs(v4.sin_port) == kDefaultStaticPeerPort,
         "an IPv4 literal with the default port");
  expect(peers[1].txt.at("pairing") == "cp_ab12" && peers[1].txt.at("worker") == "wk_9f",
         "TXT entries");
  const auto& v6 = reinterpret_cast<const sockaddr_in6&>(peers[2].address);
  expect(v6.sin6_family == AF_INET6 && ntohs(v6.sin6_port) == 7462 && v6.sin6_scope_id != 0,
         "an IPv6 literal with a zone and a port");
  expect_equal(peers[3].txt.at("pairing"), "a", "a # ends the line");
  expect(parse_static_peers("# only\n\n", "peers").empty(), "a file with no peers parses");
}

void test_parser_refuses_malformed_lines_with_their_number() {
  expect_parse_error("10.0.0.1 worker=w\n10.0.0.2 worker=w port=0\n", "2", "port");
  expect_parse_error("10.0.0.1 worker=w port=65536\n", "1", "port");
  expect_parse_error("# c\n\n10.0.0.1 worker=w port=1 port=2\n", "3", "port");
  expect_parse_error("10.0.0.1 worker=a worker=b\n", "1", "given twice");
  expect_parse_error("10.0.0.1 worker=\n", "1", "key=value");
  expect_parse_error("10.0.0.1 port=7461 fleet=f\n", "1", "name the worker");
  expect_parse_error("worker=w 10.0.0.1\n", "1", "key=value");
  expect_parse_error("worker-3.example.net worker=w\n", "1", "not an IPv4 or IPv6 address");
  expect_parse_error("[::1]:7461 worker=w\n", "1", "not an IPv4 or IPv6 address");
  expect_parse_error("1.2.3 worker=w\n", "1", "not an IPv4 or IPv6 address");
  expect_parse_error("10.0.0.1 worker=w\nh\xC3\xA4st worker=w\n", "2", "ASCII");
}

void test_files_that_cannot_be_read_fail_clearly() {
  PeersFile peers;
  expect_remote_error(RemoteErrorCode::invalid_configuration, [&] { peers.use(); },
                      "a missing file");
  expect(!peers_file(), "a refused file is not left in use");
  expect_remote_error(RemoteErrorCode::invalid_configuration,
                      [&] { set_peers_file(peers.directory.path); }, "a directory");
  peers.write("10.0.0.1 worker=w port=nine\n");
  expect_remote_error(RemoteErrorCode::invalid_configuration, [&] { peers.use(); },
                      "a malformed file");
  expect(!peers_file(), "a malformed file is not left in use");
  peers.write("10.0.0.1 worker=w\n");
  peers.use();
  expect(peers_file() == peers.path, "a good file is in use");
  set_peers_file(std::nullopt);
  expect(!peers_file(), "Bonjour is the default again");
}

void test_files_others_could_rewrite_or_that_never_end_are_refused() {
  PeersFile peers;
  peers.write("10.0.0.1 worker=w\n");
  fs::permissions(peers.path, fs::perms::others_write, fs::perm_options::add);
  expect_remote_error(RemoteErrorCode::invalid_configuration, [&] { peers.use(); },
                      "a file any user may write");
  fs::permissions(peers.path, fs::perms::others_write, fs::perm_options::remove);
  peers.use();
  expect(peers_file() == peers.path, "the same file without o+w is in use");
  set_peers_file(std::nullopt);

  const fs::path fifo = peers.directory.path / "fifo";
  expect(::mkfifo(fifo.c_str(), 0600) == 0, "made a FIFO");
  expect_remote_error(RemoteErrorCode::invalid_configuration, [&] { set_peers_file(fifo); },
                      "a FIFO, refused without blocking on it");

  // Comment lines parse, so only the size can refuse this file.
  std::string large;
  while (large.size() <= kMaxPeersFileBytes) {
    large += "# a comment line that pads the file\n";
  }
  peers.write(large);
  expect_remote_error(RemoteErrorCode::invalid_configuration, [&] { peers.use(); },
                      "a file larger than kMaxPeersFileBytes");
  large.resize(kMaxPeersFileBytes);
  large.back() = '\n';
  peers.write(large);
  peers.use();
  expect(peers_file() == peers.path, "a file of exactly kMaxPeersFileBytes is read");
}

void test_connector_takes_matching_peers_without_browsing() {
  const PairingKey key = pairing::random_pairing("svp-static-match");
  PeersFile peers;
  peers.write("# a worker is named by its pairing or its worker id\n"
              "127.0.0.1 port=7002 pairing=" + key.pairing_id + "\n"
              "127.0.0.1 port=7003 pairing=another-pairing worker=wk_1\n"
              "127.0.0.1 port=7004 worker=wk_1\n"
              "127.0.0.1 port=7005 fleet=fl_1 join=token pairing=jn_1\n");
  peers.use();

  const auto started = std::chrono::steady_clock::now();
  RemoteConnector by_pairing(
      RemoteConnectorOptions{.pairing = key, .routes = slow_bonjour_policy()});
  const std::vector<DiscoveredWorker> found = by_pairing.discover();
  expect(std::chrono::steady_clock::now() - started < kStaticLookupLimit,
         "discovery came from the file, not from a Bonjour browse");
  expect(found.size() == 1 && found[0].service_name == "peers file line 2",
         "only the line naming this pairing");
  const RouteCandidate& route = found[0].candidates.front();
  expect(found[0].candidates.size() == 1 && route.medium == RouteMedium::loopback &&
             route.interface_name.empty() && route.address.find("127.0.0.1 port 7002") == 0,
         "a loopback route with no interface pinned");

  // A worker id also finds the worker's own line (no `pairing`); a line for
  // another pairing never matches, whatever worker id it carries.
  RemoteConnector by_worker(RemoteConnectorOptions{
      .pairing = key, .worker_id = "wk_1", .routes = slow_bonjour_policy()});
  const std::vector<DiscoveredWorker> own = by_worker.discover();
  expect(own.size() == 2 && own[0].service_name == "peers file line 2" &&
             own[1].service_name == "peers file line 4",
         "this pairing's line and the worker's own line");

  const PairingKey stranger = pairing::random_pairing("svp-static-none");
  RemoteConnector nobody(
      RemoteConnectorOptions{.pairing = stranger, .routes = slow_bonjour_policy()});
  const auto before_lookup = std::chrono::steady_clock::now();
  expect_remote_error(RemoteErrorCode::worker_not_found, [&] { (void)nobody.discover(); },
                      "no line names the pairing");
  expect(std::chrono::steady_clock::now() - before_lookup < kStaticLookupLimit,
         "not found at once, without waiting for discovery");
}

void test_joins_are_found_by_txt_entry_in_the_file() {
  PeersFile peers;
  peers.write("127.0.0.1 port=7461 pairing=cp_1\n"
              "10.0.0.5 port=7462 pairing=jn_a fleet=fl_1 join=token.x worker=wk_a\n"
              "10.0.0.7 port=7462 pairing=jn_b fleet=fl_2 join=token.y\n"
              "10.0.0.8 port=7462 pairing=jn_c fleet=fl_1 join=member\n");
  peers.use();
  const auto started = std::chrono::steady_clock::now();
  const std::vector<AdvertisedService> services =
      browse_advertised_services("fleet", "fl_1", slow_bonjour_policy());
  expect(std::chrono::steady_clock::now() - started < kStaticLookupLimit, "nothing was browsed");
  expect(services.size() == 2, "the two lines with fleet=fl_1");
  expect_equal(services[0].txt.at("pairing"), "jn_a", "TXT as Bonjour would deliver it");
  expect_equal(services[0].txt.at("worker"), "wk_a", "worker entry");
  expect(services[0].txt.count("port") == 0, "the port is not a TXT entry");
  expect_equal(services[1].txt.at("join"), "member", "second record");
  expect(browse_advertised_services("fleet", "fl_none").empty(), "no line for another fleet");

  peers.write("10.0.0.5 port=oops\n");
  expect_remote_error(RemoteErrorCode::invalid_configuration,
                      [&] { (void)browse_advertised_services("fleet", "fl_1"); },
                      "a file that went bad is an error, not an empty answer");
}

void test_connects_through_the_file_without_advertising() {
  const PairingKey key = pairing::random_pairing("svp-static-connect");
  RemoteListener listener(quiet_options(key), echo_frames);
  listener.start();
  PeersFile peers;
  peers.write(loopback_line(listener.port(), "pairing=" + key.pairing_id));
  peers.use();

  RemoteConnector connector(
      RemoteConnectorOptions{.pairing = key, .routes = slow_bonjour_policy()});
  const auto started = std::chrono::steady_clock::now();
  RemoteConnection connection = connector.connect();
  expect(std::chrono::steady_clock::now() - started < kStaticLookupLimit, "no discovery wait");
  expect_equal(connection.route.service_name, "peers file line 1", "the line that answered");
  expect(connection.route.route.medium == RouteMedium::loopback &&
             connection.route.route.address.find("127.0.0.1") == 0,
         "the route is the address in the file");
  expect(connection.route.route.static_peer &&
             describe_route(connection.route.route) ==
                 "127.0.0.1:" + std::to_string(listener.port()) + " (static)",
         "the route is described by its address");
  expect_equal(connection.stream->tls_session().application_protocol, kSessionAlpn,
               "a worker session");
  StreamFrameReader reader(*connection.stream);
  StreamFrameWriter writer(*connection.stream);
  writer.write(
      Frame{.type = MessageType::hello, .body = nlohmann::json::object(), .payloads = {}});
  expect(reader.read().has_value(), "the worker answers over the session");
  expect(listener.sessions_started() == 1, "one session served");
}

void test_the_secret_still_decides_who_is_the_worker() {
  const PairingKey key = pairing::random_pairing("svp-static-auth");
  const PairingKey other = pairing::random_pairing("svp-static-decoy");
  RemoteListener real(quiet_options(key), echo_frames);
  RemoteListener decoy(quiet_options(other), echo_frames);
  real.start();
  decoy.start();
  PeersFile peers;
  const std::string named = "pairing=" + key.pairing_id;
  peers.write(loopback_line(decoy.port(), named));
  peers.use();
  RemoteConnector connector(RemoteConnectorOptions{.pairing = key});
  expect_remote_error(RemoteErrorCode::authentication_failed, [&] { (void)connector.connect(); },
                      "only a peer that holds a different secret");
  expect(decoy.sessions_started() == 0, "the decoy never served a session");

  peers.write(loopback_line(decoy.port(), named) + loopback_line(real.port(), named));
  RemoteConnection connection = connector.connect();
  expect_equal(connection.route.service_name, "peers file line 2", "the genuine worker was chosen");
  expect(real.sessions_started() == 1 && decoy.sessions_started() == 0,
         "only the worker that holds the secret served");
}

void test_the_file_is_read_again_for_each_connect() {
  const PairingKey key = pairing::random_pairing("svp-static-reread");
  const std::string named = "pairing=" + key.pairing_id;
  RemoteListener listener(quiet_options(key), echo_frames);
  listener.start();
  PeersFile peers;
  peers.write(loopback_line(free_tcp_port(), named));  // nothing listens there
  peers.use();
  RemoteConnector connector(RemoteConnectorOptions{.pairing = key});
  expect_remote_error(RemoteErrorCode::no_route, [&] { (void)connector.connect(); },
                      "a peer that is not listening");

  peers.write(loopback_line(listener.port(), named));
  RemoteConnection first = connector.connect();
  expect(first.stream != nullptr, "the peer added to the file is found by the next connect");
  first.stream->cancel();

  // A file that cannot be read now fails the connect; it never falls back to
  // Bonjour.
  fs::remove(peers.path);
  const auto started = std::chrono::steady_clock::now();
  expect_remote_error(RemoteErrorCode::invalid_configuration, [&] { (void)connector.connect(); },
                      "a file that vanished");
  expect(std::chrono::steady_clock::now() - started < kStaticLookupLimit,
         "failed at once instead of browsing");
}

// The memory a coordinator keeps for address lines, which the worker library
// backs with the pairing records (WorkerIdBook).
struct AddressMemory {
  std::mutex mutex;
  std::string last;
  std::set<std::string> others;
  std::vector<std::string> learned;

  void attach(RemoteConnectorOptions& options) {
    options.addresses.last = [this] {
      const std::lock_guard lock(mutex);
      return last;
    };
    options.addresses.others = [this] {
      const std::lock_guard lock(mutex);
      return others;
    };
    options.addresses.learned = [this](const std::string& address) {
      const std::lock_guard lock(mutex);
      learned.push_back(address);
      last = address;
    };
  }
  [[nodiscard]] std::vector<std::string> learned_so_far() {
    const std::lock_guard lock(mutex);
    return learned;
  }
};

RemoteConnectorOptions remembering(const PairingKey& key, AddressMemory& memory) {
  RemoteConnectorOptions options{.pairing = key};
  memory.attach(options);
  return options;
}

std::string address_line(std::uint16_t port) {
  return "127.0.0.1 port=" + std::to_string(port) + "\n";
}

// What RouteCandidate::address (and so the memory) holds for a loopback port.
std::string address_text(std::uint16_t port) {
  return "127.0.0.1 port " + std::to_string(port);
}

// Every handshake a listener has seen, whatever came of it.
std::size_t handshakes(const RemoteListener& listener) {
  return listener.handshakes_rejected() + listener.route_probes_served() +
         listener.sessions_started();
}

// Listeners count a connection when its handshake ends, a moment after the
// coordinator is done with it.
void settle() { std::this_thread::sleep_for(std::chrono::milliseconds(700)); }

void test_parser_accepts_address_lines() {
  const std::vector<StaticPeer> peers =
      parse_static_peers("10.0.0.9\n10.0.0.10 port=7500 # a comment\nfe80::2%lo0\n"
                         "10.0.0.11 worker=wk_1\n",
                         "peers");
  expect(peers.size() == 4, "four lines");
  expect(peers[0].is_address_line() && peers[0].txt.empty(), "an address alone");
  const auto& v4 = reinterpret_cast<const sockaddr_in&>(peers[1].address);
  expect(peers[1].is_address_line() && ntohs(v4.sin_port) == 7500, "an address and a port");
  expect(peers[2].is_address_line(), "an IPv6 address line");
  expect(!peers[3].is_address_line(), "a record line names its worker");
  // Anything else on the line must name the worker: no silent typos.
  expect_parse_error("10.0.0.1 pairin=cp_1\n", "1", "name the worker");
  expect_parse_error("10.0.0.1 port=7461 fleet=f\n", "1", "or give the address alone");
  expect_parse_error("10.0.0.1 port=0\n", "1", "port");
  expect_parse_error("worker-3.example.net\n", "1", "not an IPv4 or IPv6 address");
}

void test_joins_ignore_address_lines() {
  PeersFile peers;
  peers.write("10.0.0.1\n"
              "10.0.0.5 port=7462 pairing=jn_a fleet=fl_1 join=token.x\n"
              "10.0.0.2 port=7462\n");
  peers.use();
  const std::vector<AdvertisedService> services = browse_advertised_services("fleet", "fl_1");
  expect(services.size() == 1 && services[0].txt.at("pairing") == "jn_a",
         "only the record line is a join");
  expect(browse_advertised_services("pairing", "").empty(), "an address line has no entries");
}

void test_address_lines_find_the_worker_and_it_is_remembered() {
  const PairingKey key = pairing::random_pairing("svp-addr-learn");
  RemoteListener worker(quiet_options(key), echo_frames);
  RemoteListener decoy_a(quiet_options(pairing::random_pairing("svp-addr-decoy-a")), echo_frames);
  RemoteListener decoy_b(quiet_options(pairing::random_pairing("svp-addr-decoy-b")), echo_frames);
  worker.start();
  decoy_a.start();
  decoy_b.start();
  PeersFile peers;
  peers.write(address_line(decoy_a.port()) + address_line(worker.port()) +
              address_line(decoy_b.port()));
  peers.use();

  AddressMemory memory;
  RemoteConnector connector(remembering(key, memory));
  RemoteConnection first = connector.connect();
  expect_equal(first.route.service_name, "peers file line 2",
               "the address line the worker answered at");
  expect(first.route.route.address == address_text(worker.port()),
         "the route is the worker's address");
  expect(memory.learned_so_far() == std::vector<std::string>{address_text(worker.port())},
         "the address was learned");
  first.stream->cancel();

  // From now on the worker is tried alone: the decoys see nothing.
  settle();
  const std::size_t decoys_before = handshakes(decoy_a) + handshakes(decoy_b);
  const std::size_t probes_before = worker.route_probes_served();
  RemoteConnection second = connector.connect();
  second.stream->cancel();
  settle();
  expect(handshakes(decoy_a) + handshakes(decoy_b) == decoys_before,
         "a connect with a known address handshakes with no other peer");
  expect(worker.route_probes_served() == probes_before + 1 && second.route.probes.size() == 1,
         "one route probe on the worker, one handshake per connect");
  expect(memory.learned_so_far().size() == 1, "an address that did not change is not learned again");
}

void test_a_stale_address_is_corrected() {
  const PairingKey key = pairing::random_pairing("svp-addr-stale");
  RemoteListener worker(quiet_options(key), echo_frames);
  RemoteListener decoy(quiet_options(pairing::random_pairing("svp-addr-moved")), echo_frames);
  RemoteListener outsider(quiet_options(pairing::random_pairing("svp-addr-outside")), echo_frames);
  worker.start();
  decoy.start();
  outsider.start();
  PeersFile peers;
  peers.write(address_line(decoy.port()) + address_line(worker.port()));
  peers.use();

  // The worker moved: its remembered address is now another Mac's.
  AddressMemory memory;
  memory.last = address_text(decoy.port());
  RemoteConnector connector(remembering(key, memory));
  RemoteConnection connection = connector.connect();
  expect_equal(connection.route.service_name, "peers file line 2", "found at its new address");
  expect(memory.learned_so_far() == std::vector<std::string>{address_text(worker.port())},
         "the new address replaced the stale one");
  connection.stream->cancel();

  // An address that is not in the file is never dialed, remembered or not.
  memory.last = address_text(outsider.port());
  memory.learned.clear();
  RemoteConnection again = connector.connect();
  again.stream->cancel();
  settle();
  expect(handshakes(outsider) == 0, "a remembered address outside the file is not dialed");
  expect(memory.learned_so_far() == std::vector<std::string>{address_text(worker.port())},
         "and is replaced by the address that answered");
}

void test_a_restarting_worker_is_retryable_not_refused() {
  const PairingKey key = pairing::random_pairing("svp-addr-restart");
  RemoteListener decoy(quiet_options(pairing::random_pairing("svp-addr-bystander")), echo_frames);
  decoy.start();
  const std::uint16_t worker_port = free_tcp_port();  // the worker is not up yet
  PeersFile peers;
  peers.write(address_line(decoy.port()) + address_line(worker_port));
  peers.use();

  AddressMemory memory;
  RemoteConnector connector(remembering(key, memory));
  // The decoy fails the TLS handshake. That is some other Mac, not a worker
  // that does not hold the secret, so the build may retry.
  expect_remote_error(RemoteErrorCode::no_route, [&] { (void)connector.connect(); },
                      "worker down, another peer refuses TLS");
  expect(memory.learned_so_far().empty(), "nothing learned from a failure");

  RemoteListenerOptions restarted = quiet_options(key);
  restarted.port = worker_port;
  RemoteListener worker(std::move(restarted), echo_frames);
  worker.start();
  RemoteConnection connection = connector.connect();
  expect_equal(connection.route.service_name, "peers file line 2",
               "the retry finds the restarted worker");
  connection.stream->cancel();

  // A record line that names the worker keeps the permanent answer.
  peers.write(loopback_line(decoy.port(), "pairing=" + key.pairing_id));
  expect_remote_error(RemoteErrorCode::authentication_failed, [&] { (void)connector.connect(); },
                      "a line that names the worker, answered by another secret");
}

void test_record_lines_come_first_and_other_claims_last() {
  const PairingKey key = pairing::random_pairing("svp-addr-order");
  RemoteListener worker(quiet_options(key), echo_frames);
  RemoteListener decoy(quiet_options(pairing::random_pairing("svp-addr-claimed")), echo_frames);
  worker.start();
  decoy.start();
  PeersFile peers;
  // A record line that names the worker answers before any address line is
  // dialed, so the decoy on the line above it is never handshaken with.
  peers.write(address_line(decoy.port()) +
              loopback_line(worker.port(), "pairing=" + key.pairing_id));
  peers.use();
  AddressMemory memory;
  RemoteConnector connector(remembering(key, memory));
  RemoteConnection by_record = connector.connect();
  expect_equal(by_record.route.service_name, "peers file line 2",
               "the record line answered");
  by_record.stream->cancel();

  // Without a record line, the address another pairing answered at comes last.
  peers.write(address_line(decoy.port()) + address_line(worker.port()));
  memory.last.clear();
  memory.learned.clear();
  memory.others = {address_text(decoy.port())};
  RemoteConnection by_address = connector.connect();
  expect_equal(by_address.route.service_name, "peers file line 2",
               "the unclaimed address line answered");
  by_address.stream->cancel();
  settle();
  expect(handshakes(decoy) == 0, "the claimed address was never tried");

  // Two workers swapped addresses: the worker now answers where another
  // pairing last did, and that claimed line is still tried, last.
  memory.last.clear();
  memory.learned.clear();
  memory.others = {address_text(worker.port())};
  const std::size_t decoy_before = handshakes(decoy);
  RemoteConnection by_claim = connector.connect();
  expect_equal(by_claim.route.service_name, "peers file line 2",
               "the worker is found at an address another pairing claimed");
  expect(memory.learned_so_far() == std::vector<std::string>{address_text(worker.port())},
         "and that address is learned for it");
  by_claim.stream->cancel();
  // The unclaimed line was measured before it, and refused the secret.
  expect(by_claim.route.probes.size() == 1, "the claimed round measured only the worker");
  settle();
  expect(handshakes(decoy) > decoy_before, "the unclaimed line was tried first");
}

void test_a_dead_line_is_skipped_when_the_remembered_address_wins() {
  const PairingKey key = pairing::random_pairing("svp-addr-dead");
  RemoteListener worker(quiet_options(key), echo_frames);
  worker.start();
  PeersFile peers;
  peers.write(address_line(free_tcp_port()) + address_line(worker.port()));  // nothing listens first
  peers.use();
  AddressMemory memory;
  memory.last = address_text(worker.port());
  RemoteConnector connector(remembering(key, memory));
  RemoteConnection connection = connector.connect();
  expect(connection.route.probes.size() == 1, "only the remembered address was measured");
  expect(memory.learned_so_far().empty(), "it already was the remembered address");
}

// A TCP port that accepts connections and never answers, as a vacant address
// that drops packets does.
struct SilentAcceptor {
  int descriptor = ::socket(AF_INET, SOCK_STREAM, 0);
  std::uint16_t port = 0;

  SilentAcceptor() {
    sockaddr_in address{};
    address.sin_len = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof(address);
    if (::bind(descriptor, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
        ::listen(descriptor, 16) != 0 ||
        ::getsockname(descriptor, reinterpret_cast<sockaddr*>(&address), &length) != 0) {
      throw std::runtime_error("cannot listen on a loopback port");
    }
    port = ntohs(address.sin_port);
  }
  ~SilentAcceptor() { ::close(descriptor); }
  SilentAcceptor(const SilentAcceptor&) = delete;
  SilentAcceptor& operator=(const SilentAcceptor&) = delete;
};

void test_a_vacant_remembered_address_does_not_hold_up_the_search() {
  const PairingKey key = pairing::random_pairing("svp-addr-vacant");
  RemoteListener worker(quiet_options(key), echo_frames);
  worker.start();
  const SilentAcceptor vacant;
  PeersFile peers;
  peers.write(address_line(vacant.port) + address_line(worker.port()));
  peers.use();

  AddressMemory memory;
  memory.last = address_text(vacant.port);  // where the worker used to be
  RemoteConnectorOptions options = remembering(key, memory);
  options.transport.handshake_timeout = std::chrono::seconds(1);
  options.routes.wake_window = std::chrono::seconds(30);
  const auto started = std::chrono::steady_clock::now();
  RemoteConnector connector(options);
  RemoteConnection connection = connector.connect();
  expect(std::chrono::steady_clock::now() - started < std::chrono::seconds(10),
         "the other lines were tried after one handshake timeout, not after the wake window");
  expect(memory.learned_so_far() == std::vector<std::string>{address_text(worker.port())},
         "and the new address was learned");
}

void test_an_ipv6_address_line_connects() {
  const PairingKey key = pairing::random_pairing("svp-addr-v6");
  RemoteListener worker(quiet_options(key), echo_frames);
  worker.start();
  PeersFile peers;
  peers.write("::1 port=" + std::to_string(worker.port()) + "\n");
  peers.use();
  AddressMemory memory;
  RemoteConnector connector(remembering(key, memory));
  RemoteConnection connection = connector.connect();
  expect(connection.route.route.medium == RouteMedium::loopback, "::1 is a loopback route");
  expect(memory.learned_so_far() == std::vector<std::string>{"::1 port " +
                                                             std::to_string(worker.port())},
         "the IPv6 address is learned as it prints");
}

}  // namespace

int main() {
  return run_tests(
      "svp-exec-static-peers-tests",
      {
          {"parser accepts the documented format", test_parser_accepts_the_documented_format},
          {"parser refuses malformed lines with their number",
           test_parser_refuses_malformed_lines_with_their_number},
          {"files that cannot be read fail clearly", test_files_that_cannot_be_read_fail_clearly},
          {"files others could rewrite or that never end are refused",
           test_files_others_could_rewrite_or_that_never_end_are_refused},
          {"connector takes matching peers without browsing",
           test_connector_takes_matching_peers_without_browsing},
          {"joins are found by TXT entry in the file",
           test_joins_are_found_by_txt_entry_in_the_file},
          {"connects through the file without advertising",
           test_connects_through_the_file_without_advertising},
          {"the secret still decides who is the worker",
           test_the_secret_still_decides_who_is_the_worker},
          {"the file is read again for each connect", test_the_file_is_read_again_for_each_connect},
          {"parser accepts address lines", test_parser_accepts_address_lines},
          {"joins ignore address lines", test_joins_ignore_address_lines},
          {"address lines find the worker and it is remembered",
           test_address_lines_find_the_worker_and_it_is_remembered},
          {"a stale address is corrected", test_a_stale_address_is_corrected},
          {"a restarting worker is retryable, not refused",
           test_a_restarting_worker_is_retryable_not_refused},
          {"record lines come first and other claims last",
           test_record_lines_come_first_and_other_claims_last},
          {"a dead line is skipped when the remembered address wins",
           test_a_dead_line_is_skipped_when_the_remembered_address_wins},
          {"a vacant remembered address does not hold up the search",
           test_a_vacant_remembered_address_does_not_hold_up_the_search},
          {"an IPv6 address line connects", test_an_ipv6_address_line_connects},
      });
}
