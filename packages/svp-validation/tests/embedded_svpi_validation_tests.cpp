#include "iso_bmff_test_container.hpp"

#include "svp/package/embedded_svpi.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/embedded_svpi_transport_validator.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include <zip.h>

namespace {

using svp::validation::test::write_test_container;
using svp::validation::test::write_u32;

void require(bool condition) {
  if (!condition) {
    throw std::runtime_error("embedded SVPI validation test requirement failed");
  }
}

void write_payload(const std::filesystem::path& path) {
  int error = 0;
  zip_t* archive = zip_open(path.string().c_str(), ZIP_CREATE | ZIP_TRUNCATE, &error);
  require(archive != nullptr);
  static constexpr char binding[] = R"({
    "bindings":[{
      "media_role":"primary_source",
      "identity":{"full_file_blake3":{
        "state":"present",
        "value":"blake3:0000000000000000000000000000000000000000000000000000000000000000"
      }}
    }]
  })";
  zip_source_t* source = zip_source_buffer(
      archive, binding, sizeof(binding) - 1, 0);
  require(source != nullptr);
  require(zip_file_add(archive, "media_binding.json", source,
                       ZIP_FL_OVERWRITE) >= 0);
  require(zip_close(archive) == 0);
}

bool has_code(const svp::validation::ValidationReport& report,
              std::string_view code) {
  return std::ranges::any_of(report.errors, [&](const auto& finding) {
    return finding.code == code;
  });
}

}  // namespace

int main() {
  const auto root = std::filesystem::temp_directory_path() /
      ("svp-embedded-validation-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);

  const auto clean = root / "clean.mp4";
  const auto payload = root / "payload.svpi";
  const auto embedded = root / "embedded.mp4";
  write_test_container(clean);
  write_payload(payload);

  svp::validation::EmbeddedSvpiTransportValidatorOptions options;

  auto report = svp::validation::validate_embedded_svpi_transport(clean, options);
  require(has_code(report, svp::validation::kCodeIsoBmffSvpiNotFound));
  require(report.embedding_transport.status == "no_embedded_svpi");
  require(report.embedding_transport.container_kind == "mp4");

  const auto unsupported = root / "unsupported.avif";
  write_test_container(unsupported, "avif");
  report = svp::validation::validate_embedded_svpi_transport(
      unsupported, options);
  require(has_code(
      report, svp::validation::kCodeIsoBmffUnsupportedContainer));
  require(report.embedding_transport.status == "unsupported_container");

  const auto non_bmff = root / "unsupported.mkv";
  {
    std::ofstream file(non_bmff, std::ios::binary);
    file.write("not an ISO BMFF container", 25);
  }
  report = svp::validation::validate_embedded_svpi_transport(
      non_bmff, options);
  require(has_code(
      report, svp::validation::kCodeIsoBmffUnsupportedContainer));
  require(!has_code(
      report, svp::validation::kCodeIsoBmffBoxStructureInvalid));
  require(report.embedding_transport.status == "unsupported_container");

  const auto malformed = root / "malformed.mov";
  write_test_container(malformed, "qt  ");
  {
    std::fstream file(
        malformed, std::ios::binary | std::ios::in | std::ios::out);
    file.seekp(28);
    write_u32(file, 1024);
  }
  report = svp::validation::validate_embedded_svpi_transport(
      malformed, options);
  require(has_code(
      report, svp::validation::kCodeIsoBmffBoxStructureInvalid));
  require(report.embedding_transport.status == "malformed_container");

  require(svp::package::embed_svpi_in_iso_bmff(clean, payload, embedded).success);
  report = svp::validation::validate_embedded_svpi_transport(embedded, options);
  require(report.embedding_transport.status == "valid");
  require(has_code(report, svp::validation::kCodeIsoBmffEmbeddedSvpiInvalid));
  require(has_code(report, svp::validation::kCodeIsoBmffSvpiMediaBindingMismatch));

  // An embedded SVPI whose own bytes are no package at all.
  const auto damaged_payload = root / "damaged.svpi";
  const auto damaged = root / "damaged.mp4";
  std::ofstream(damaged_payload, std::ios::binary) << "not a ZIP archive";
  require(svp::package::embed_svpi_in_iso_bmff(clean, damaged_payload, damaged).success);
  report = svp::validation::validate_embedded_svpi_transport(damaged, options);
  require(report.embedding_transport.embedded_package_status == "unreadable");
  require(report.status == svp::validation::ValidationStatus::invalid);
  require(has_code(report, svp::validation::kCodeIsoBmffEmbeddedSvpiInvalid));

  const auto inspection = svp::package::inspect_embedded_svpi(embedded);
  std::fstream tamper(embedded, std::ios::binary | std::ios::in | std::ios::out);
  tamper.seekp(static_cast<std::streamoff>(
      inspection.embeddings.front().payload_offset));
  tamper.put('X');
  tamper.close();
  report = svp::validation::validate_embedded_svpi_transport(embedded, options);
  require(has_code(report, svp::validation::kCodeIsoBmffSvpiPayloadHashMismatch));

  std::error_code ignored;
  std::filesystem::remove_all(root, ignored);
  return 0;
}
