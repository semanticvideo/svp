#include "svpi_embedding_validation.hpp"

#include "block_stream_validation.hpp"
#include "embedding_index_validation.hpp"
#include "embedding_validation.hpp"
#include "spec_assets.hpp"
#include "sqlite_index_access.hpp"
#include "svp/models/reference_model_set.hpp"
#include "svp/package/embedded_svpi.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/package_probe.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <exception>
#include <fstream>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace svp::validation {
namespace {

constexpr std::string_view kManifestEntry = "manifest.json";
constexpr std::string_view kIndexSqliteEntry = "index/index.sqlite";
// Unique names for the copy of an embedded sidecar; a clash is retried.
constexpr int kTemporaryNameAttempts = 32;

nlohmann::json load_json_file(const std::filesystem::path& path) {
  std::ifstream input{path};
  if (!input) {
    throw std::runtime_error("could not open JSON file: " + path.string());
  }
  return nlohmann::json::parse(input);
}

// The schemas the full package validator loads for the embedding checks.
EmbeddingSchemas load_embedding_schemas(const std::filesystem::path& schema_root) {
  return EmbeddingSchemas{
      .embedding_set = load_json_file(schema_root / "embedding-set.schema.json"),
      .embedding_index_record = load_json_file(schema_root / "embedding-index-record.schema.json"),
      .embedding_coverage = load_json_file(schema_root / "embedding-coverage.schema.json"),
      .transcript_chunk_record =
          load_json_file(schema_root / "transcript-chunk-record.schema.json"),
      .schema_root = schema_root,
  };
}

// Block stream findings under the embeddings directory, e.g.
// "/embeddings/embeddings.blocks.svpez@0".
std::string embedding_finding_path_prefix() {
  return "/" +
         std::filesystem::path{std::string{svp::package::kEmbeddingBlocksPath}}
             .parent_path()
             .string() +
         "/";
}

// Traverses the block streams and keeps only the embedding stream's findings:
// the depth and mask streams are outside the SVPI embedding checks.
EmbeddingBlockEvidence embedding_block_evidence(ValidationReport& report,
                                                const ValidationCodeRegistry& registry,
                                                const std::filesystem::path& sidecar,
                                                const svp::package::PackageLayout& layout) {
  ValidationReport traversal;
  EmbeddingBlockEvidence evidence = add_block_stream_findings(traversal, registry, sidecar, layout);
  const std::string prefix = embedding_finding_path_prefix();
  for (const auto* bucket : {&traversal.errors, &traversal.warnings, &traversal.infos}) {
    for (const auto& finding : *bucket) {
      if (finding.path.starts_with(prefix)) {
        add_finding(report, finding);
      }
    }
  }
  return evidence;
}

std::filesystem::path unique_temporary_sidecar_path() {
  const auto base = std::filesystem::temp_directory_path();
  std::random_device random;
  const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
  for (int attempt = 0; attempt < kTemporaryNameAttempts; ++attempt) {
    std::ostringstream name;
    name << "svp-validator-sidecar-" << ticks << "-" << random() << "-" << attempt << ".svpi";
    auto path = base / name.str();
    if (!std::filesystem::exists(path)) {
      return path;
    }
  }
  throw std::runtime_error("could not allocate a temporary SVPI path");
}

// The block stream traversal and the SQLite copy open the ZIP by path, so a
// sidecar embedded in an ISO BMFF container is copied out first. Empty for a
// plain .svpi.
std::optional<TemporaryFile> copy_of_embedded_sidecar(const std::filesystem::path& package_path) {
  const auto probe = svp::package::probe_package(package_path);
  if (probe.has_svpi_extension || !probe.iso_bmff.signature_present) {
    return std::nullopt;
  }
  TemporaryFile copy{unique_temporary_sidecar_path()};
  const auto extracted =
      svp::package::extract_embedded_svpi(package_path, copy.path(), /*overwrite_output=*/true);
  if (!extracted.success) {
    throw std::runtime_error("the embedded SVPI could not be read: " + extracted.error_message);
  }
  return copy;
}

void add_embedding_index_row_findings(ValidationReport& report,
                                      const ValidationCodeRegistry& registry,
                                      const std::filesystem::path& sidecar,
                                      const svp::package::PackageLayout& layout,
                                      const EmbeddingRecordSet& records,
                                      EmbeddingSourceLayers& layers) {
  // A missing index is reported by the SVPI index checks.
  if (!layout.has_entry(std::string{kIndexSqliteEntry})) {
    return;
  }
  try {
    const auto sqlite = extract_package_entry_to_temp_file(sidecar, kIndexSqliteEntry);
    const auto database = open_read_only_database(sqlite.path());
    const auto table_names = read_user_table_names(*database);
    add_embedding_index_findings(report, registry, *database, table_names, records, layers);
  } catch (const std::exception& error) {
    add_finding(report, make_finding(registry, kCodeEmbeddingIndexMismatch,
                                     "/" + std::string{kIndexSqliteEntry},
                                     std::string{"embedding index checks could not finish: "} +
                                         error.what()));
  }
}

// A core-only sidecar keeps a directory marker for every declared section, so
// only a file under the section counts as content.
bool section_has_files(const svp::package::PackageLayout& layout, const std::string& section) {
  const std::string prefix = section + "/";
  for (auto entry = layout.entries.lower_bound(prefix);
       entry != layout.entries.end() && entry->starts_with(prefix); ++entry) {
    if (!entry->ends_with('/')) {
      return true;
    }
  }
  return false;
}

}  // namespace

bool is_semantic_svpi(const std::filesystem::path& package_path,
                      const svp::package::PackageLayout& layout) {
  const auto manifest_bytes = svp::package::read_package_entry(package_path,
                                                               std::string{kManifestEntry});
  if (!manifest_bytes.has_value()) {
    return false;
  }
  const auto manifest = nlohmann::json::parse(manifest_bytes.value(), nullptr, false);
  if (!manifest.is_object()) {
    return false;
  }
  const auto sections = manifest.find("sections");
  if (sections == manifest.end() || !sections->is_object()) {
    return false;
  }
  for (const auto& section : sections->items()) {
    if (section_has_files(layout, section.key())) {
      return true;
    }
  }
  return false;
}

void add_svpi_embedding_findings(ValidationReport& report,
                                 const ValidationCodeRegistry& registry,
                                 const std::filesystem::path& package_path,
                                 const svp::package::PackageLayout& layout,
                                 const std::filesystem::path& registry_root,
                                 const std::filesystem::path& schema_root) {
  if (!is_semantic_svpi(package_path, layout)) {
    return;
  }
  const EmbeddingSchemas schemas = load_embedding_schemas(schema_root);
  const auto reference_models = svp::models::load_reference_model_set(
      registry_root / std::string{kReferenceModelSetAsset});

  std::optional<TemporaryFile> embedded_copy;
  try {
    embedded_copy = copy_of_embedded_sidecar(package_path);
  } catch (const std::exception& error) {
    add_finding(report, make_finding(registry, kCodeEmbeddingRecordInvalid,
                                     "/" + std::string{svp::package::kEmbeddingIndexPath},
                                     std::string{"embedding checks could not finish: "} +
                                         error.what()));
    return;
  }
  const std::filesystem::path sidecar = embedded_copy ? embedded_copy->path() : package_path;

  const EmbeddingBlockEvidence blocks = embedding_block_evidence(report, registry, sidecar, layout);
  EmbeddingSourceLayers layers{sidecar, layout};
  const EmbeddingRecordSet records = add_embedding_findings(
      report, registry, sidecar, layout, blocks, layers, schemas, reference_models);
  add_embedding_index_row_findings(report, registry, sidecar, layout, records, layers);
}

}  // namespace svp::validation
