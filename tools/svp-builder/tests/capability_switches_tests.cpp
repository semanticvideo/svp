#include "svp/builder/capability_switches.hpp"

#include "engine/build_inputs_digest.hpp"

#include "svp/exec/blake3_digest.hpp"

#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using svp::builder::CapabilitySwitches;

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

// Every on/off combination of every switch.
std::vector<CapabilitySwitches> every_combination() {
  const auto fields = svp::builder::capability_switch_fields();
  std::vector<CapabilitySwitches> combinations;
  for (std::size_t mask = 0; mask < (std::size_t{1} << fields.size()); ++mask) {
    CapabilitySwitches switches;
    for (std::size_t bit = 0; bit < fields.size(); ++bit) {
      switches.*fields[bit].member = (mask & (std::size_t{1} << bit)) == 0;
    }
    combinations.push_back(switches);
  }
  return combinations;
}

bool rejects(const nlohmann::json& value) {
  try {
    (void)svp::builder::capability_switches_from_json(value);
  } catch (const std::invalid_argument&) {
    return true;
  }
  return false;
}

// Every embedding category is on by default, and face capture is off: its
// pictures identify people (RC2 §24).
void test_defaults() {
  const CapabilitySwitches defaults;
  for (const auto& field : svp::builder::capability_switch_fields()) {
    const bool face_capture = field.member == &CapabilitySwitches::face_capture;
    require(defaults.*field.member == !face_capture, std::string(field.name) + " default");
    require(field.flag == "--" + [&] {
              std::string flag(field.name);
              for (char& c : flag) c = c == '_' ? '-' : c;
              return flag;
            }(),
            std::string(field.name) + " has the matching CLI flag");
  }
  require(svp::builder::capability_switch_fields().size() == 5, "five switches");
  std::cout << "defaults: PASS\n";
}

void test_json_round_trip_and_strictness() {
  for (const CapabilitySwitches& switches : every_combination()) {
    const nlohmann::json value = svp::builder::capability_switches_to_json(switches);
    require(value.size() == svp::builder::capability_switch_fields().size(),
            "every switch is serialized");
    require(svp::builder::capability_switches_from_json(value) == switches, "switches round trip");
  }
  const nlohmann::json good = svp::builder::capability_switches_to_json({});
  for (const auto& field : svp::builder::capability_switch_fields()) {
    nlohmann::json missing = good;
    missing.erase(std::string(field.name));
    require(rejects(missing), std::string(field.name) + " missing is refused");
    for (const nlohmann::json& bad : {nlohmann::json("yes"), nlohmann::json(true),
                                      nlohmann::json("ON"), nlohmann::json(nullptr)}) {
      nlohmann::json changed = good;
      changed[std::string(field.name)] = bad;
      require(rejects(changed), std::string(field.name) + " = " + bad.dump() + " is refused");
    }
  }
  nlohmann::json unknown = good;
  unknown["relationship_embeddings"] = "off";
  require(rejects(unknown), "an unknown switch is refused");
  require(rejects(nlohmann::json::array()), "a non-object is refused");
  std::cout << "json round trip and strictness: PASS\n";
}

void test_distinct_build_input_digests() {
  svp::exec::SourceFingerprintRecord source;
  source.size_bytes = 42;
  source.blake3 = svp::exec::blake3_digest(std::string_view("source"));
  std::set<std::string> digests;
  for (const CapabilitySwitches& switches : every_combination()) {
    svp::builder::BuildPipelineOptions options;
    options.source_path = "clip.mp4";
    options.output_path = "clip.svp";
    options.capability_switches = switches;
    const nlohmann::json description =
        svp::builder::engine::describe_build_inputs(options, source, nlohmann::json::object(), {});
    require(description.at("options").at("capability_switches") ==
                svp::builder::capability_switches_to_json(switches),
            "the digest describes the switches");
    digests.insert(svp::builder::engine::build_inputs_blake3(description));
  }
  require(digests.size() == every_combination().size(),
          "every switch combination has its own build input digest");
  std::cout << "distinct build input digests: PASS\n";
}

}  // namespace

int main() {
  try {
    test_defaults();
    test_json_round_trip_and_strictness();
    test_distinct_build_input_digests();
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << "\n";
    return 1;
  }
  return 0;
}
