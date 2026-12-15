#pragma once

// Builds small packages with embedding output for the embedding validation
// tests: one shot with its designated frame, one visible-text observation,
// model records for the embedding sets, empty depth and mask block indexes,
// their embedding rows through the shared block writer, and the index
// written by the shared index writer. Every value is made up.

#include "svp/package/embedding_block_writer.hpp"
#include "svp/validation/report.hpp"

#include <nlohmann/json.hpp>
#include <sqlite3.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace svp::validation::test {

inline constexpr std::string_view kShotId = "shot_000001";
inline constexpr std::string_view kFrameId = "frame_000006";
inline constexpr std::int64_t kFramePtsUs = 250'000;
inline constexpr std::string_view kTextRegionId = "text_region_000001";
inline constexpr std::string_view kTextObservationId = "text_obs_000001";
inline constexpr std::int64_t kTextRegionStartUs = 1'000'000;
inline constexpr std::int64_t kTextRegionEndUs = 1'500'000;

// Makes the block at `block_offset` of a staged block stream claim more bytes
// than the stream has, so the traversal stops there.
void break_block(const std::filesystem::path& blocks_path, std::uint64_t block_offset);

struct FixtureRow {
  svp::package::EmbeddingRow row;
  std::vector<float> vector;
};

// A vector that replaces a row's block after the index is written, so the
// writer's own vector checks do not stop the defect from reaching the
// validator. `dimension` is the block's declared vector length.
struct VectorOverride {
  std::vector<float> values;
  std::uint32_t dimension = 0;
};

// The fixture sets: text search, vision frame-stretch and vision crop-fit
// contracts of the reference models.
[[nodiscard]] const svp::package::EmbeddingSetDescriptor& text_set();
[[nodiscard]] const svp::package::EmbeddingSetDescriptor& vision_set();
[[nodiscard]] const svp::package::EmbeddingSetDescriptor& crop_set();

struct PackageSpec {
  std::vector<FixtureRow> rows;
  // provenance/embedding_coverage.json; none makes a legacy package.
  std::optional<nlohmann::json> coverage;
  // Edits staged files after the embeddings are committed and before the
  // index is written.
  std::function<void(const std::filesystem::path& staging)> edit_staging;
  // Edits the written index (opened read-write with the vector module).
  std::function<void(sqlite3& database)> edit_index;
  // Replaces vectors by row ID after the index is written.
  std::map<std::string, VectorOverride> vector_overrides;
  // Edits staged files after the index is written, for defects the index
  // writer would refuse.
  std::function<void(const std::filesystem::path& staging)> edit_after_index;
  // The sets declared before the rows are added; each must be used by a row.
  std::vector<svp::package::EmbeddingSetDescriptor> sets = {text_set(), vision_set()};
};


// A unit vector of `dimension` floats from a fixed seed.
[[nodiscard]] std::vector<float> unit_vector(std::uint32_t dimension, std::uint32_t seed);

[[nodiscard]] FixtureRow text_observation_row();
[[nodiscard]] FixtureRow shot_keyframe_row();
// Rows for every source of the default package.
[[nodiscard]] std::vector<FixtureRow> complete_rows();

// provenance/model_hashes.jsonl records for every fixture set's bundle.
[[nodiscard]] std::vector<nlohmann::json> model_hash_records();

[[nodiscard]] nlohmann::json coverage_record(
    const std::map<std::string, std::string>& omitted_category_switches = {});

[[nodiscard]] std::vector<nlohmann::json> read_jsonl(const std::filesystem::path& path);
void write_jsonl(const std::filesystem::path& path, const std::vector<nlohmann::json>& records);

// Stages a completed transcript without words (RC2 §16.2.5 item 7), as every
// real build has one by the time its embeddings are joined: zero transcript
// chunks are required.
void write_completed_empty_transcript(const std::filesystem::path& staging);

// Writes the index of the staged files, and the package of them, with the
// manifest every test package has.
void write_test_index(const std::filesystem::path& staging);
void write_test_package(const std::filesystem::path& package,
                        const std::filesystem::path& staging);
// The strict validator's report under the repository's schemas and registries.
[[nodiscard]] ValidationReport validate_test_package(const std::filesystem::path& package);

// A package built from `spec`, kept until the returned object goes away.
class BuiltPackage {
 public:
  BuiltPackage(const std::string& name, const PackageSpec& spec);
  ~BuiltPackage();
  BuiltPackage(const BuiltPackage&) = delete;
  BuiltPackage& operator=(const BuiltPackage&) = delete;

  [[nodiscard]] const std::filesystem::path& package() const noexcept { return package_; }
  [[nodiscard]] ValidationReport validate() const;

 private:
  std::filesystem::path root_;
  std::filesystem::path package_;
};

[[nodiscard]] ValidationReport build_and_validate(const std::string& name,
                                                  const PackageSpec& spec);

// The findings of the embedding code family, from every report bucket.
[[nodiscard]] std::vector<ValidationFinding> embedding_findings(const ValidationReport& report);

[[nodiscard]] bool has_finding(const std::vector<ValidationFinding>& findings,
                               std::string_view code,
                               std::string_view path);

[[nodiscard]] bool has_code(const std::vector<ValidationFinding>& findings, std::string_view code);

void require(bool condition, const std::string& what);

}  // namespace svp::validation::test
