#pragma once

// provenance/embedding_coverage.json (RC2 §16.2.4,
// spec/schemas/embedding-coverage.schema.json): what the build requested for
// each required embedding category. It states the request, never a failure:
// a category whose producer fails ends the build instead.
//
// The record lists exactly the categories this builder has producers for
// (§16.2.4 rule 6): a category whose producer has not landed is left out,
// never recorded as omitted_by_request. Each listed category is `enabled`,
// or `omitted_by_request` with the switch that requested it when its
// capability switch is off.

#include "embedding_coverage_switches.hpp"

#include "svp/builder/capability_switches.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <span>
#include <string_view>

namespace svp::builder {

inline constexpr std::string_view kEmbeddingCoverageRecordPath =
    "provenance/embedding_coverage.json";
inline constexpr std::string_view kEmbeddingCoverageSchemaVersion = "svp-embedding-coverage-1";

// The record for the produced `categories` under `switches`.
[[nodiscard]] nlohmann::json make_embedding_coverage_record(
    std::span<const svp::package::EmbeddingCoverageCategory> categories, const CapabilitySwitches& switches);

// Writes `record` to staging_dir/provenance/embedding_coverage.json through a
// temporary file renamed into place. Throws std::runtime_error on failure.
void write_embedding_coverage_record(const std::filesystem::path& staging_dir,
                                     const nlohmann::json& record);

}  // namespace svp::builder
