#include "svpi_embedding_validation.hpp"

#include "block_stream_validation.hpp"
#include "embedding_index_validation.hpp"
#include "embedding_validation.hpp"
#include "index_validation.hpp"
#include "spec_assets.hpp"
#include "sqlite_index_access.hpp"
#include "svp/models/reference_model_set.hpp"
#include "svp/package/embedded_svpi.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/package_contract.hpp"
#include "svp/package/package_probe.hpp"
#include "temporary_path.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace svp::validation {
namespace {

constexpr std::string_view kIndexSqliteEntry = "index/index.sqlite";

// The block stream traversal and the SQLite copy open the ZIP by path, so a
// sidecar embedded in an ISO BMFF container is copied out first. Empty for a
// plain .svpi.
std::optional<TemporaryFile> copy_of_embedded_sidecar(const std::filesystem::path& package_path) {
  const auto probe = svp::package::probe_package(package_path);
  if (probe.has_svpi_extension || !probe.iso_bmff.signature_present) {
    return std::nullopt;
  }
  TemporaryFile copy{unique_temporary_path("svp-validator-sidecar-", ".svpi")};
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
    add_required_index_table_findings(report, registry, table_names);
    add_embedding_index_findings(report, registry, *database, table_names, records, layers);
  } catch (const std::exception& error) {
    add_finding(report, make_finding(registry, kCodeEmbeddingIndexMismatch,
                                     "/" + std::string{kIndexSqliteEntry},
                                     std::string{"embedding index checks could not finish: "} +
                                         error.what()));
  }
}

// Every sidecar fills these sections, core-only ones included: media/ holds
// the audio measurements, and index/ and provenance/ the required spine.
constexpr std::array<std::string_view, 3> kSpineSections{"media", "index", "provenance"};

// A core-only sidecar keeps an empty directory for every section, so only a
// file under the section counts as content.
bool section_has_files(const svp::package::PackageLayout& layout, std::string_view section) {
  const std::string prefix = std::string{section} + "/";
  for (auto entry = layout.entries.lower_bound(prefix);
       entry != layout.entries.end() && entry->starts_with(prefix); ++entry) {
    if (!entry->ends_with('/')) {
      return true;
    }
  }
  return false;
}

}  // namespace

bool is_semantic_svpi(const svp::package::PackageLayout& layout) {
  return std::ranges::any_of(
      svp::package::required_package_layout(), [&](const auto& requirement) {
        return requirement.kind ==
                   svp::package::PackageLayoutRequirementKind::required_top_level_section &&
               std::ranges::find(kSpineSections, requirement.path) == kSpineSections.end() &&
               section_has_files(layout, requirement.path);
      });
}

void add_svpi_embedding_findings(ValidationReport& report,
                                 const ValidationCodeRegistry& registry,
                                 const std::filesystem::path& package_path,
                                 const svp::package::PackageLayout& layout,
                                 const std::filesystem::path& registry_root,
                                 const std::filesystem::path& schema_root) {
  if (!is_semantic_svpi(layout)) {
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

  const EmbeddingBlockEvidence blocks =
      add_embedding_block_stream_findings(report, registry, sidecar, layout);
  EmbeddingSourceLayers layers{sidecar, layout};
  const EmbeddingRecordSet records = add_embedding_findings(
      report, registry, sidecar, layout, blocks, layers, schemas, reference_models);
  add_embedding_index_row_findings(report, registry, sidecar, layout, records, layers);
}

}  // namespace svp::validation
