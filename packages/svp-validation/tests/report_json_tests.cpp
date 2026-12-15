// A report always serializes, whatever bytes a package put into a finding.

#include "svp/validation/package_equivalence.hpp"
#include "svp/validation/report_json.hpp"

#include <nlohmann/json.hpp>

#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace svp::validation;

// A stray continuation byte, a byte UTF-8 never uses, and a truncated
// three-byte sequence at the end.
const std::string kBroken = "before\x80\xff" "after\xe2\x82";
const std::string kValid = "caf\xc3\xa9 \xe2\x82\xac";

void require(bool condition, const std::string& what) {
  if (!condition) {
    throw std::runtime_error("requirement failed: " + what);
  }
}

bool keeps_its_readable_text(const nlohmann::json& value) {
  const auto text = value.get<std::string>();
  return text.starts_with("before") && text.find("after") != std::string::npos;
}

ValidationFinding finding_of(const std::string& text) {
  return {.code = "ERR_TEST", .severity = FindingSeverity::error, .message = text, .path = text};
}

void test_validation_report() {
  ValidationReport report;
  report.errors = {finding_of(kBroken), finding_of(kValid)};
  report.warnings = {finding_of(kBroken)};
  report.embedding_transport.present = true;
  report.embedding_transport.major_brand = kBroken;
  report.embedding_transport.compatible_brands = {kBroken};
  const nlohmann::json json = report;
  const auto read = nlohmann::json::parse(json.dump(2));
  require(read == json, "the report reads back as it was written");
  require(keeps_its_readable_text(read.at("errors").at(0).at("message")) &&
              keeps_its_readable_text(read.at("errors").at(0).at("path")) &&
              keeps_its_readable_text(read.at("warnings").at(0).at("message")) &&
              keeps_its_readable_text(read.at("embedding_transport").at("major_brand")) &&
              keeps_its_readable_text(read.at("embedding_transport").at("compatible_brands").at(0)),
          "invalid bytes do not cost the rest of their text");
  require(read.at("errors").at(1).at("message") == kValid, "valid text is unchanged");
}

void test_single_finding() {
  const nlohmann::json json = finding_of(kBroken);
  require(keeps_its_readable_text(nlohmann::json::parse(json.dump()).at("message")),
          "a finding serialized on its own does too");
}

void test_equivalence_report() {
  EquivalenceReport report;
  report.findings = {{.entry = kBroken, .location = kBroken, .detail = kValid, .measured = 0.1}};
  report.exact_fallbacks = {kBroken};
  const nlohmann::json json = report;
  const auto read = nlohmann::json::parse(json.dump(2));
  require(keeps_its_readable_text(read.at("findings").at(0).at("location")) &&
              keeps_its_readable_text(read.at("exact_fallbacks").at(0)) &&
              read.at("findings").at(0).at("detail") == kValid &&
              read.at("findings").at(0).at("measured") == 0.1,
          "an equivalence report survives the same bytes and keeps its values");
}

}  // namespace

int main() {
  try {
    test_validation_report();
    test_single_finding();
    test_equivalence_report();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
