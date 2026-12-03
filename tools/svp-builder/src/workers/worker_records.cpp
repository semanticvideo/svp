#include "svp/exec/remote/static_peers.hpp"
#include "svp/exec/worker/advertised_records.hpp"
#include "svp/exec/worker/worker_layout.hpp"
#include "workers_cli.hpp"

#include <exception>
#include <iostream>
#include <string>

namespace svp::builder::workers {

using namespace svp::exec::worker;

int run_worker_records(const WorkerCliOptions& options) {
  if (options.port == 0 || options.join_port == 0) {
    std::cerr << "svp-builder worker records: a worker on port 0 has no fixed port to list\n";
    return 2;
  }
  if (options.port == options.join_port) {
    std::cerr << "svp-builder worker records: --port and --join-port must differ\n";
    return 2;
  }
  // A coordinator's peers file takes only an IP address literal; a host name
  // would make it refuse the whole file. The address must be one bare word
  // (no port=, no comment, which would clash with or hide the fields this
  // prints), and the peers parser decides that it is an address.
  std::string refused;
  if (options.address.find_first_of(" \t\r\n#") != std::string::npos) {
    refused = "give the address alone";
  } else {
    try {
      const auto peers = svp::exec::remote::parse_static_peers(options.address + "\n", "--address");
      if (peers.size() != 1 || !peers.front().is_address_line()) {
        refused = "no address given";
      }
    } catch (const std::exception& error) {
      refused = error.what();
    }
  }
  if (!refused.empty()) {
    std::cerr << "svp-builder worker records: --address must be an IPv4 or IPv6 address: "
              << refused << "\n";
    return 2;
  }
  for (const auto& record :
       current_advertisements(WorkerLayout{.root = options.root}, options.port, options.join_port)) {
    std::cout << advertisement_line(options.address, record) << "\n";
  }
  return 0;
}

}  // namespace svp::builder::workers
