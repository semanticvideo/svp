#include "signal_health/signal_health_context.hpp"

namespace svp::validation::signal_health {

void SignalHealthContext::add(std::string_view code, const std::string& path,
                              const std::string& message) const {
  add_finding(report, make_finding(registry, code, path, message));
}

std::string entry_path(std::string_view entry) {
  return "/" + std::string{entry};
}

std::string record_path(std::size_t line) {
  return entry_path(kRecordsEntry) + ":" + std::to_string(line);
}

}  // namespace svp::validation::signal_health
