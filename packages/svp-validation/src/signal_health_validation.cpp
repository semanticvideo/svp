#include "signal_health_validation.hpp"

#include "signal_health/record_validation.hpp"
#include "signal_health/recorded_ids.hpp"
#include "signal_health/summary_validation.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <stdexcept>

namespace svp::validation {
namespace {

nlohmann::json load_schema(const std::filesystem::path& path) {
  std::ifstream input(path);
  if (!input) {
    throw std::runtime_error("could not open schema: " + path.string());
  }
  return nlohmann::json::parse(input);
}

}  // namespace

void add_signal_health_findings(ValidationReport& report,
                                const ValidationCodeRegistry& registry,
                                const std::filesystem::path& package_path,
                                const svp::package::PackageLayout& layout,
                                const std::filesystem::path& schema_root) {
  const nlohmann::json record_schema =
      load_schema(schema_root / "signal-health-observation.schema.json");
  const nlohmann::json summary_schema =
      load_schema(schema_root / "signal-health-summary.schema.json");

  const signal_health::SignalHealthContext context{
      .report = report,
      .registry = registry,
      .package_path = package_path,
      .layout = layout,
      .stream_ids = signal_health::recorded_audio_stream_ids(package_path, layout),
      .processor_ids = signal_health::processor_record_ids(package_path, layout),
  };
  const signal_health::SummaryStreams summary =
      signal_health::check_summary(context, summary_schema);
  const signal_health::RecordTotalsByTarget totals =
      signal_health::check_records(context, record_schema, summary);
  signal_health::check_summary_covers_records(context, summary, totals);
}

}  // namespace svp::validation
