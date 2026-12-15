#include "speaker_voice/voice_sidecar.hpp"

#include "embedding_category_validation.hpp"
#include "embedding_records.hpp"
#include "embedding_source_layers.hpp"
#include "embedding_test_package.hpp"
#include "speaker_embedding_validation.hpp"

#include "svp/package/media_binding.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/package/svpi_writer.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/svpi_validator.hpp"
#include "svp/validation/validator.hpp"

#include <filesystem>
#include <fstream>

namespace svp::builder::test {
namespace {

namespace fs = std::filesystem;
using namespace svp::validation;
using svp::validation::test::require;

const fs::path kSpecRoot = fs::path{SVP_SOURCE_DIR} / "spec";
constexpr std::string_view kBindingId = "mb_primary_000001";

nlohmann::json sidecar_manifest() {
  nlohmann::json sections;
  for (const char* section : {"transcript", "timeline", "text", "colors", "entities", "spatial",
                              "relationships", "embeddings"}) {
    sections[section] = {{"state", "generated"}};
  }
  return {{"format", "svpi"},
          {"svpi_version", svp::package::kSvpiVersion},
          {"svp_version", "1.0-rc.2"},
          {"package_id", "svpi_speaker_voice"},
          {"media_binding_ref", "media_binding.json"},
          {"primary_media_binding_id", kBindingId},
          {"sections", sections}};
}

// Bound to media nobody has: identity is not what these sidecars test.
svp::package::MediaBindingDocument pending_binding() {
  svp::package::MediaBinding binding;
  binding.binding_id = std::string(kBindingId);
  binding.media_role = "primary_source";
  binding.media_id = "media_src_000001";
  binding.binding_contract = std::string(svp::package::kSvpiBindingContract);
  binding.verification_state = "pending";
  binding.container_format = "unknown";
  binding.location_hints.original_filename = "made_up.mov";
  binding.identity.blake3_state = svp::package::Blake3State::pending;
  binding.identity.blake3_state_reason = "made-up media";
  svp::package::MediaBindingDocument document;
  document.primary_binding_id = std::string(kBindingId);
  document.bindings.push_back(binding);
  return document;
}

std::vector<ValidationFinding> checked_voice_findings(const fs::path& sidecar) {
  const auto registry =
      load_validation_code_registry(kSpecRoot / "registries" / "validation-codes.json");
  const auto schema = [](const char* file) {
    std::ifstream input(kSpecRoot / "schemas" / file);
    return nlohmann::json::parse(input);
  };
  const EmbeddingSchemas schemas{
      .embedding_set = schema("embedding-set.schema.json"),
      .embedding_index_record = schema("embedding-index-record.schema.json"),
      .embedding_coverage = schema("embedding-coverage.schema.json"),
      .transcript_chunk_record = schema("transcript-chunk-record.schema.json"),
      .schema_root = kSpecRoot / "schemas"};
  const auto layout = svp::package::read_package_layout(sidecar);
  require(layout.has_value(), "sidecar readable");
  for (const auto& entry : layout.value().entries) {
    require(!entry.ends_with(".wav"), "the sidecar carries no WAV");
  }
  ValidationReport report;
  const auto records =
      read_embedding_records(report, registry, sidecar, layout.value(), schemas);
  EmbeddingSourceLayers layers{sidecar, layout.value()};
  speaker_embedding_validation().check_category({.report = report,
                                                 .registry = registry,
                                                 .records = records,
                                                 .layers = layers,
                                                 .schemas = schemas,
                                                 .state = EmbeddingCategoryState::enabled});
  return voice_findings_of(report);
}

}  // namespace

void with_voice_sidecar(const VoicePackageContents& contents, const std::string& name,
                        const std::function<void(const fs::path&)>& use) {
  auto spec = voice_package_spec(contents);
  spec.edit_after_index = [&](const fs::path& staging) {
    std::ofstream(staging / "provenance" / "interlace_events.jsonl") << "";
    const fs::path sidecar = staging.parent_path() / "test.svpi";
    require(svp::package::write_svpi_package(sidecar, staging, sidecar_manifest(),
                                             pending_binding()),
            "sidecar written");
    use(sidecar);
  };
  const svp::validation::test::BuiltPackage package{name, spec};
}

std::vector<ValidationFinding> sidecar_voice_findings(const VoicePackageContents& contents,
                                                      const std::string& name) {
  std::vector<ValidationFinding> findings;
  with_voice_sidecar(contents, name, [&](const fs::path& sidecar) {
    const auto report = validate_svpi_package(
        sidecar, {.validation_codes_path = kSpecRoot / "registries" / "validation-codes.json",
                  .registry_root_path = kSpecRoot / "registries",
                  .schema_root_path = kSpecRoot / "schemas"});
    require(report.errors.empty(), name + " is a valid sidecar:" + describe(report.errors));
    findings = checked_voice_findings(sidecar);
  });
  return findings;
}

std::vector<ValidationFinding> posing_sidecar_voice_findings(const VoicePackageContents& contents,
                                                             const std::string& name) {
  std::vector<ValidationFinding> findings;
  with_voice_sidecar(contents, name, [&](const fs::path& sidecar) {
    const fs::path posing = fs::path(sidecar).replace_filename("posing.svp");
    fs::copy_file(sidecar, posing);
    findings = voice_findings_of(validate_package(
        posing, {.validation_codes_path = kSpecRoot / "registries" / "validation-codes.json",
                 .registry_root_path = kSpecRoot / "registries",
                 .schema_root_path = kSpecRoot / "schemas"}));
  });
  return findings;
}

}  // namespace svp::builder::test
