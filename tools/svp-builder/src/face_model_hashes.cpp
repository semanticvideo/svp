#include "face_model_hashes.hpp"

#include "embedding_model_hashes.hpp"
#include "embedding_required_sources.hpp"
#include "model_lock_file.hpp"
#include "processor_provenance.hpp"

#include "svp/models/model_lock.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <string>

namespace svp::builder {
namespace {

// The manifest role of the file a model runs from.
constexpr const char* kModelFileRole = "model";

}  // namespace

std::vector<nlohmann::json> face_model_hash_records(const std::filesystem::path& staging_dir,
                                                    const std::filesystem::path& model_cache_dir) {
  std::vector<nlohmann::json> records;
  for (const nlohmann::json& processor :
       read_embedding_source_records(staging_dir, kProcessorsJsonl)) {
    if (processor.value("id", "") != svp::vision::face_capture::kFaceCaptureProcessorId) continue;
    const svp::models::ModelLock lock =
        svp::models::load_model_lock(model_cache_dir / kModelLockFileName);
    for (const char* role : {"detector", "matcher"}) {
      const svp::models::ModelLockEntry& entry = locked_model_bundle(
          lock, processor.at("models").at(role).at("model_bundle_id").get<std::string>());
      records.push_back(model_hash_record(
          entry, locked_model_file_digest(entry, kModelFileRole), model_cache_dir));
    }
  }
  return records;
}

}  // namespace svp::builder
