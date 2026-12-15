// RC2 §27 rule 6: every fixture in fixtures/schemas/<schema-name>/valid MUST
// validate against spec/schemas/<schema-name>.schema.json, and every fixture
// in invalid/ MUST fail, under the validator's schema subset
// (fixtures/schemas/README.md).

#include "json_schema_subset.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

constexpr std::string_view kSchemaSuffix = ".schema.json";

nlohmann::json read_json(const fs::path& path) {
  std::ifstream input(path);
  if (!input) {
    throw std::runtime_error("cannot read " + path.string());
  }
  return nlohmann::json::parse(input);
}

std::vector<fs::path> sorted_entries(const fs::path& directory) {
  std::vector<fs::path> entries;
  if (fs::is_directory(directory)) {
    for (const auto& entry : fs::directory_iterator(directory)) {
      entries.push_back(entry.path());
    }
  }
  std::sort(entries.begin(), entries.end());
  return entries;
}

}  // namespace

int main() {
  const fs::path source_root{SVP_SOURCE_DIR};
  const auto fixture_root = source_root / "fixtures" / "schemas";
  const auto schema_root = source_root / "spec" / "schemas";

  std::size_t checked = 0;
  std::vector<std::string> failures;
  try {
    for (const auto& folder : sorted_entries(fixture_root)) {
      if (!fs::is_directory(folder)) {
        continue;
      }
      const auto schema_name = folder.filename().string();
      const auto schema_path = schema_root / (schema_name + std::string{kSchemaSuffix});
      if (!fs::exists(schema_path)) {
        failures.push_back(folder.string() + " names no schema in spec/schemas");
        continue;
      }
      const auto schema = read_json(schema_path);
      std::size_t valid_count = 0;
      std::size_t invalid_count = 0;
      for (const bool expect_valid : {true, false}) {
        for (const auto& fixture : sorted_entries(folder / (expect_valid ? "valid" : "invalid"))) {
          if (fixture.extension() != ".json") {
            continue;
          }
          const bool is_valid =
              svp::validation::validate_json_schema_subset(read_json(fixture), schema).empty();
          if (is_valid != expect_valid) {
            failures.push_back(fixture.string() +
                               (expect_valid ? " fails its schema" : " passes its schema"));
          }
          ++(expect_valid ? valid_count : invalid_count);
          ++checked;
        }
      }
      if (valid_count == 0 || invalid_count == 0) {
        failures.push_back(folder.string() + " lacks a valid or an invalid fixture");
      }
    }
  } catch (const std::exception& error) {
    failures.push_back(error.what());
  }

  if (checked == 0) {
    failures.push_back("no schema fixtures found under " + fixture_root.string());
  }
  for (const auto& failure : failures) {
    std::cerr << failure << '\n';
  }
  return failures.empty() ? 0 : 1;
}
