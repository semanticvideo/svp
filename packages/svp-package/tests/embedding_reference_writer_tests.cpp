// The shared embedding reference writer: owning references land on their
// records, every other field and the record order stay, and a rejected
// reference leaves the owner file unchanged.

#include "svp/package/embedding_reference_writer.hpp"

#include <nlohmann/json.hpp>

#include <cassert>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using svp::package::EmbeddingOwnerReference;
using svp::package::EmbeddingReferenceError;

constexpr const char* kEntry = "timeline/scenes.jsonl";

fs::path make_staging(const std::string& name) {
  const fs::path staging = fs::temp_directory_path() / ("svp-embedding-reference-writer-" + name);
  fs::remove_all(staging);
  fs::create_directories(staging / "timeline");
  return staging;
}

void write_owners(const fs::path& staging, const std::vector<nlohmann::json>& records) {
  std::ofstream output(staging / kEntry);
  for (const nlohmann::json& record : records) {
    output << record.dump() << '\n';
  }
}

std::string read_file(const fs::path& path) {
  std::ifstream input(path);
  std::stringstream contents;
  contents << input.rdbuf();
  return contents.str();
}

std::vector<nlohmann::json> read_owners(const fs::path& staging) {
  std::vector<nlohmann::json> records;
  std::ifstream input(staging / kEntry);
  std::string line;
  while (std::getline(input, line)) {
    records.push_back(nlohmann::json::parse(line));
  }
  return records;
}

const std::vector<nlohmann::json> kOwners{
    {{"id", "scene_000002"}, {"start_us", 0}, {"end_us", 10}},
    {{"id", "scene_000001"}, {"start_us", 10}, {"end_us", 20}},
};

void test_references_land_on_their_owners() {
  const fs::path staging = make_staging("land");
  write_owners(staging, kOwners);
  const std::vector<EmbeddingOwnerReference> references{
      {"scene_000001", "visual_embedding_ref", "embed_a"},
      {"scene_000001", "text_embedding_ref", "embed_b"},
  };
  svp::package::write_embedding_references(staging, kEntry, "id", references);

  std::vector<nlohmann::json> expected = kOwners;
  for (const EmbeddingOwnerReference& reference : references) {
    expected[1][reference.field] = reference.embedding_id;
  }
  assert(read_owners(staging) == expected);
  fs::remove_all(staging);
}

void test_no_references_leave_the_file_untouched() {
  const fs::path staging = make_staging("none");
  svp::package::write_embedding_references(staging, kEntry, "id", {});
  assert(!fs::exists(staging / kEntry));
  fs::remove_all(staging);
}

void expect_rejected(const std::vector<EmbeddingOwnerReference>& references) {
  const fs::path staging = make_staging("rejected");
  write_owners(staging, kOwners);
  const std::string before = read_file(staging / kEntry);
  bool rejected = false;
  try {
    svp::package::write_embedding_references(staging, kEntry, "id", references);
  } catch (const EmbeddingReferenceError&) {
    rejected = true;
  }
  assert(rejected);
  assert(read_file(staging / kEntry) == before);
  fs::remove_all(staging);
}

void test_rejected_references_leave_the_file_unchanged() {
  expect_rejected({{"scene_000009", "visual_embedding_ref", "embed_a"}});
  expect_rejected({{"scene_000001", "visual_embedding_ref", "embed_a"},
                   {"scene_000001", "visual_embedding_ref", "embed_b"}});
}

}  // namespace

int main() {
  test_references_land_on_their_owners();
  test_no_references_leave_the_file_untouched();
  test_rejected_references_leave_the_file_unchanged();
  return 0;
}
