#include "blob_ref_json.hpp"

#include "message_fields.hpp"

namespace svp::exec::worker::detail {

nlohmann::json blob_ref_to_json(const BlobRef& blob) {
  return nlohmann::json{{"blake3", blake3_hex(blob.blake3)}, {"bytes", blob.bytes}};
}

BlobRef blob_ref_from_json(const nlohmann::json& value, std::string_view path) {
  require_object(value, path);
  reject_unknown_fields(value, {"blake3", "bytes"}, path);
  return BlobRef{.blake3 = required_blake3_hex(value, "blake3", path),
                 .bytes = required_unsigned(value, "bytes", path)};
}

nlohmann::json blob_refs_to_json(const std::vector<BlobRef>& blobs) {
  nlohmann::json array = nlohmann::json::array();
  for (const BlobRef& blob : blobs) {
    array.push_back(blob_ref_to_json(blob));
  }
  return array;
}

std::vector<BlobRef> blob_refs_from_json(const nlohmann::json& body, std::string_view name,
                                         std::string_view path) {
  const nlohmann::json& array = required_array(body, name, path);
  std::vector<BlobRef> blobs;
  blobs.reserve(array.size());
  const std::string item_path = child_path(path, name);
  for (const nlohmann::json& item : array) {
    blobs.push_back(blob_ref_from_json(item, item_path));
  }
  return blobs;
}

}  // namespace svp::exec::worker::detail
