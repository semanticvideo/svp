#include "embedding_model_hashes.hpp"

#include "model_lock_file.hpp"

#include "svp/models/manifest.hpp"
#include "svp/models/model_lock.hpp"
#include "svp/models/reference_model_set.hpp"
#include "svp/validation/runtime_resources.hpp"

#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <system_error>

namespace svp::builder {
namespace {

constexpr const char* kBundleManifestFileName = "model.svpmodel.json";

// The reference model set the packaged validator checks embedding sets
// against, from the same runtime resources.
svp::models::ReferenceModelSet reference_models() {
  return svp::models::load_reference_model_set(svp::validation::reference_model_set_path(
      svp::validation::resolve_default_runtime_resource_paths()));
}

// The bundle file role of the set's embedding contract (RC2 §5.10): the file
// whose digest the set records.
const std::string& contract_model_file_role(const svp::models::ReferenceModelSet& reference,
                                            const svp::vision::ProducedEmbeddingSet& set) {
  for (const svp::models::ReferenceModel& model : reference.models) {
    if (model.model_id != set.model_id) continue;
    for (const svp::models::EmbeddingContract& contract : model.embedding_contracts) {
      if (contract.preprocessing_id == set.preprocessing_id) return contract.model_file_role;
    }
  }
  throw EmbeddingModelHashError("embedding set " + set.id +
                                " names no embedding contract of the reference model set");
}

// The manifest of the cached bundle with `model_bundle_id`.
svp::models::ModelBundleManifest bundle_manifest(const std::filesystem::path& model_cache_dir,
                                                 const std::string& model_bundle_id) {
  std::error_code error;
  for (const auto& entry : std::filesystem::directory_iterator(model_cache_dir, error)) {
    const std::filesystem::path path = entry.path() / kBundleManifestFileName;
    if (!entry.is_directory() || !std::filesystem::is_regular_file(path)) continue;
    svp::models::ModelBundleManifest manifest = svp::models::load_model_bundle_manifest(path);
    if (manifest.model_bundle_id == model_bundle_id) {
      return manifest;
    }
  }
  throw EmbeddingModelHashError("model bundle " + model_bundle_id + " has no manifest in " +
                                model_cache_dir.string());
}

void add_optional(nlohmann::json& record, const char* key,
                  const std::optional<std::string>& value) {
  if (value.has_value()) record[key] = *value;
}

}  // namespace

const svp::models::ModelLockEntry& locked_model_bundle(const svp::models::ModelLock& lock,
                                              const std::string& model_bundle_id) {
  for (const svp::models::ModelLockEntry& entry : lock.models) {
    if (entry.model_bundle_id == model_bundle_id) {
      return entry;
    }
  }
  throw EmbeddingModelHashError("model bundle " + model_bundle_id +
                                " is not in the model lock");
}

std::string locked_model_file_digest(const svp::models::ModelLockEntry& entry, const std::string& role) {
  for (const svp::models::ModelBundleFile& file : entry.files) {
    if (file.role == role) {
      return file.blake3.hex_value();
    }
  }
  throw EmbeddingModelHashError("model bundle " + entry.model_bundle_id +
                                " locks no file with the " + role + " role");
}

nlohmann::json model_hash_record(const svp::models::ModelLockEntry& entry,
                                 const std::string& file_digest,
                                 const std::filesystem::path& model_cache_dir) {
  const svp::models::ModelBundleManifest manifest =
      bundle_manifest(model_cache_dir, entry.model_bundle_id);
  nlohmann::json record = {{"id", manifest.model_id},
                           {"model_bundle_id", entry.model_bundle_id}};
  add_optional(record, "name", manifest.display_name);
  add_optional(record, "source_registry", manifest.source_registry);
  add_optional(record, "source_slug", manifest.source_slug);
  add_optional(record, "source_revision", manifest.source_revision);
  record["license"] = manifest.license;
  record["blake3"] = file_digest;
  record["bundle_blake3"] = entry.bundle_blake3.hex_value();
  return record;
}

std::vector<nlohmann::json> embedding_model_hash_records(
    std::span<const svp::vision::ProducedEmbeddingSet> sets,
    const std::filesystem::path& model_cache_dir) {
  std::vector<nlohmann::json> records;
  if (sets.empty()) {
    return records;
  }
  const svp::models::ModelLock lock =
      svp::models::load_model_lock(model_cache_dir / kModelLockFileName);
  const svp::models::ReferenceModelSet reference = reference_models();
  std::set<std::string> written;
  for (const svp::vision::ProducedEmbeddingSet& set : sets) {
    if (!written.insert(set.model_bundle_id).second) continue;
    const svp::models::ModelLockEntry& entry = locked_model_bundle(lock, set.model_bundle_id);
    const std::string bundle_digest = entry.bundle_blake3.hex_value();
    const std::string file_digest =
        locked_model_file_digest(entry, contract_model_file_role(reference, set));
    if (entry.model_id != set.model_id || bundle_digest != set.model_blake3 ||
        file_digest != set.model_file_blake3) {
      throw EmbeddingModelHashError("embedding set " + set.id +
                                    " does not match its locked bundle " +
                                    set.model_bundle_id);
    }
    records.push_back(model_hash_record(entry, file_digest, model_cache_dir));
  }
  return records;
}

void write_model_hash_records(const std::filesystem::path& staging_dir,
                              std::span<const nlohmann::json> records) {
  const std::filesystem::path path = staging_dir / std::string(kModelHashesPath);
  const std::filesystem::path temporary = path.string() + ".tmp";
  std::error_code error;
  std::filesystem::create_directories(path.parent_path(), error);
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    for (const nlohmann::json& record : records) out << record.dump() << '\n';
    if (!out.flush()) {
      std::filesystem::remove(temporary, error);
      throw std::runtime_error("cannot write " + temporary.string());
    }
  }
  std::filesystem::rename(temporary, path, error);
  if (error) {
    std::filesystem::remove(temporary, error);
    throw std::runtime_error("cannot write " + path.string());
  }
}

}  // namespace svp::builder
