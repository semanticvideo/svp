#include "svp/exec/worker/advertised_records.hpp"
#include "svp/exec/worker/worker_layout.hpp"
#include "workers_cli.hpp"

#include <iostream>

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
  for (const auto& record :
       current_advertisements(WorkerLayout{.root = options.root}, options.port, options.join_port)) {
    std::cout << advertisement_line(options.address, record) << "\n";
  }
  return 0;
}

}  // namespace svp::builder::workers
