#pragma once

// BlobRef = {"blake3":"<hex>","bytes":n} (transfer_messages.hpp), shared by
// every worker codec that names blobs. Strict: unknown members are rejected.

#include "svp/exec/worker/transfer_messages.hpp"

#include <nlohmann/json.hpp>
#include <string_view>
#include <vector>

namespace svp::exec::worker::detail {

[[nodiscard]] nlohmann::json blob_ref_to_json(const BlobRef& blob);
[[nodiscard]] BlobRef blob_ref_from_json(const nlohmann::json& value, std::string_view path);
[[nodiscard]] nlohmann::json blob_refs_to_json(const std::vector<BlobRef>& blobs);
// The array `name` of `body`.
[[nodiscard]] std::vector<BlobRef> blob_refs_from_json(const nlohmann::json& body,
                                                       std::string_view name,
                                                       std::string_view path);

}  // namespace svp::exec::worker::detail
