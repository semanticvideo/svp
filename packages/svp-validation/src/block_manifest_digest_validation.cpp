#include "block_manifest_digest_validation.hpp"

#include "digest_hex.hpp"
#include "record_file_reader.hpp"
#include "svp/package/binary_blocks_manifest.hpp"

#include <blake3.h>

#include <array>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>
#include <vector>

namespace svp::validation {
namespace {

constexpr std::string_view kDigestReportPath =
    "/index/index_manifest.json#/created_from/binary_blocks_manifest_blake3";
// The prefixed form every created_from reference is recorded in (§17.6).
constexpr std::string_view kBlake3DigestPrefix = "blake3:";

void add_issue(ValidationReport& report, const ValidationCodeRegistry& registry,
               std::string message) {
  add_finding(report, make_finding(registry, kCodeIndexManifestInvalid,
                                   std::string{kDigestReportPath}, std::move(message)));
}

std::string prefixed_blake3(const std::string& bytes) {
  blake3_hasher hasher;
  blake3_hasher_init(&hasher);
  blake3_hasher_update(&hasher, bytes.data(), bytes.size());
  std::array<std::uint8_t, 32> digest{};
  blake3_hasher_finalize(&hasher, digest.data(), digest.size());
  return std::string{kBlake3DigestPrefix} + digest_hex(digest);
}

}  // namespace

void add_block_manifest_digest_findings(ValidationReport& report,
                                        const ValidationCodeRegistry& registry,
                                        const std::filesystem::path& package_path,
                                        const svp::package::PackageLayout& layout,
                                        const nlohmann::json& index_manifest) {
  const auto created_from = index_manifest.find("created_from");
  if (created_from == index_manifest.end() || !created_from->is_object()) {
    return;  // The manifest schema check reports the missing field.
  }
  const auto recorded = created_from->find("binary_blocks_manifest_blake3");
  if (recorded == created_from->end() || !recorded->is_string()) {
    return;
  }

  std::vector<nlohmann::json> records;
  for (const auto entry : svp::package::kBlockIndexRecordPaths) {
    if (!layout.has_entry(std::string{entry})) {
      // The missing required entry is the primary defect and is reported by
      // the block stream checks; the commitment cannot be recomputed.
      return;
    }
    const auto result = read_json_lines_from_package(package_path, std::string{entry});
    if (!result.has_value()) {
      add_issue(report, registry,
                "binary_blocks_manifest_blake3 cannot be recomputed: " + std::string{entry} +
                    " is not readable: " + result.error_message);
      return;
    }
    for (const auto& record : result.records) {
      records.push_back(record.value);
    }
  }

  std::string manifest_bytes;
  try {
    manifest_bytes = svp::package::canonical_binary_blocks_manifest(records);
  } catch (const std::exception& error) {
    add_issue(report, registry,
              std::string{"binary_blocks_manifest_blake3 cannot be recomputed: "} + error.what());
    return;
  }
  if (prefixed_blake3(manifest_bytes) != recorded->get<std::string>()) {
    add_issue(report, registry,
              "binary_blocks_manifest_blake3 differs from the canonical block manifest of the "
              "package's block index records.");
  }
}

}  // namespace svp::validation
