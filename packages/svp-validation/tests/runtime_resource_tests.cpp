#include "iso_bmff_test_container.hpp"

#include "svp/core/executable_path.hpp"
#include "svp/package/embedded_svpi.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/embedded_svpi_transport_validator.hpp"
#include "svp/validation/report.hpp"
#include "svp/validation/runtime_resources.hpp"
#include "svp/validation/svpi_validator.hpp"
#include "svp/validation/validator.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <unistd.h>

namespace {

#define CHECK(condition)                                                     \
  do {                                                                       \
    if (!(condition)) {                                                       \
      std::cerr << "CHECK failed: " #condition " at " << __FILE__ << ":"      \
                << __LINE__ << "\n";                                         \
      std::abort();                                                           \
    }                                                                         \
  } while (false)

class TemporaryDirectory {
 public:
  explicit TemporaryDirectory(std::string name)
      : path_(std::filesystem::temp_directory_path() /
              (std::move(name) + "-" + std::to_string(getpid()))) {
    std::filesystem::remove_all(path_);
    std::filesystem::create_directories(path_);
  }

  ~TemporaryDirectory() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }

  const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

class CurrentDirectoryGuard {
 public:
  CurrentDirectoryGuard()
      : original_(std::filesystem::current_path()) {}
  ~CurrentDirectoryGuard() {
    std::error_code error;
    std::filesystem::current_path(original_, error);
  }

 private:
  std::filesystem::path original_;
};

std::filesystem::path copy_test_executable(
    const std::filesystem::path& destination) {
  std::filesystem::create_directories(destination.parent_path());
  std::filesystem::copy_file(svp::core::resolve_current_executable(), destination);
  std::filesystem::permissions(
      destination,
      std::filesystem::perms::owner_exec |
          std::filesystem::perms::group_exec |
          std::filesystem::perms::others_exec,
      std::filesystem::perm_options::add);
  return destination;
}

void copy_validation_codes(const std::filesystem::path& resource_root) {
  const auto registry_root = resource_root / "registries";
  std::filesystem::create_directories(registry_root);
  std::filesystem::create_directories(resource_root / "schemas");
  std::filesystem::copy_file(
      std::filesystem::path(SVP_SOURCE_DIR) / "spec" / "registries" /
          "validation-codes.json",
      registry_root / "validation-codes.json");
}

void copy_runtime_resources(const std::filesystem::path& resource_root) {
  const auto source_root = std::filesystem::path(SVP_SOURCE_DIR) / "spec";
  for (const auto& directory : {"registries", "schemas"}) {
    std::filesystem::create_directories(resource_root / directory);
    std::filesystem::copy(
        source_root / directory, resource_root / directory,
        std::filesystem::copy_options::recursive |
            std::filesystem::copy_options::overwrite_existing);
  }
}

std::string read_bytes(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

std::set<std::filesystem::path> relative_files(
    const std::filesystem::path& root) {
  std::set<std::filesystem::path> files;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
    if (entry.is_regular_file()) {
      files.insert(entry.path().lexically_relative(root));
    }
  }
  return files;
}

void test_installed_layout_and_symlink_resolution() {
  TemporaryDirectory temporary("svp-runtime-installed-layout");
  const auto executable =
      copy_test_executable(temporary.path() / "prefix" / "bin" / "tool");
  const auto resource_root = temporary.path() / "prefix" / "share" / "svp";
  copy_runtime_resources(resource_root);

  const auto resources =
      svp::validation::resolve_default_runtime_resource_paths(executable);
  const auto canonical_resource_root =
      std::filesystem::weakly_canonical(resource_root);
  CHECK(resources.registry_root_path == canonical_resource_root / "registries");
  CHECK(resources.schema_root_path == canonical_resource_root / "schemas");

  const auto symlink = temporary.path() / "links" / "tool";
  std::filesystem::create_directories(symlink.parent_path());
  std::filesystem::create_symlink(executable, symlink);
  const auto symlink_resources =
      svp::validation::resolve_default_runtime_resource_paths(symlink);
  CHECK(symlink_resources.registry_root_path ==
        canonical_resource_root / "registries");
}

void test_multi_configuration_layout() {
  TemporaryDirectory temporary("svp-runtime-multi-config-layout");
  const auto executable = copy_test_executable(
      temporary.path() / "prefix" / "bin" / "Debug" / "tool");
  const auto resource_root = temporary.path() / "prefix" / "share" / "svp";
  copy_runtime_resources(resource_root);

  const auto resources =
      svp::validation::resolve_default_runtime_resource_paths(executable);
  CHECK(resources.registry_root_path ==
        std::filesystem::weakly_canonical(resource_root) / "registries");
  CHECK(resources.attempted_resource_roots.size() == 2);
}

void test_incomplete_first_candidate_falls_back_to_complete_second() {
  TemporaryDirectory temporary("svp-runtime-incomplete-first-candidate");
  const auto executable = copy_test_executable(
      temporary.path() / "prefix" / "bin" / "Debug" / "tool");
  copy_validation_codes(temporary.path() / "prefix" / "bin" / "share" /
                        "svp");
  const auto complete_root = temporary.path() / "prefix" / "share" / "svp";
  copy_runtime_resources(complete_root);

  const auto resources =
      svp::validation::resolve_default_runtime_resource_paths(executable);
  CHECK(resources.registry_root_path ==
        std::filesystem::weakly_canonical(complete_root) / "registries");
  CHECK(resources.attempted_resource_roots.size() == 2);
}

void test_explicit_override_precedence_and_derivation() {
  TemporaryDirectory temporary("svp-runtime-explicit-override");
  const auto executable =
      copy_test_executable(temporary.path() / "prefix" / "bin" / "tool");
  copy_runtime_resources(temporary.path() / "prefix" / "share" / "svp");
  const auto explicit_codes = temporary.path() / "custom" / "registries" /
                              "validation-codes.json";
  copy_validation_codes(temporary.path() / "custom");

  const auto resources = svp::validation::resolve_validation_resource_paths(
      explicit_codes, {}, {}, executable);
  CHECK(resources.validation_codes_path == explicit_codes);
  CHECK(resources.registry_root_path == explicit_codes.parent_path());
  CHECK(resources.schema_root_path == temporary.path() / "custom" / "schemas");
  CHECK(resources.attempted_resource_roots.empty());
}

void test_explicit_root_precedence() {
  TemporaryDirectory temporary("svp-runtime-explicit-roots");
  const auto explicit_codes = temporary.path() / "codes" / "validation.json";
  const auto registry_root = temporary.path() / "registry-root";
  const auto schema_root = temporary.path() / "schema-root";
  const auto resources = svp::validation::resolve_validation_resource_paths(
      explicit_codes, registry_root, schema_root);
  CHECK(resources.validation_codes_path == explicit_codes);
  CHECK(resources.registry_root_path == registry_root);
  CHECK(resources.schema_root_path == schema_root);
}

void test_invalid_explicit_override_does_not_fall_back() {
  TemporaryDirectory temporary("svp-runtime-invalid-override");
  const auto invalid_codes = temporary.path() / "missing.json";
  svp::validation::ValidatorOptions options;
  options.validation_codes_path = invalid_codes;
  const auto report = svp::validation::validate_package(
      std::filesystem::path(SVP_VALID_FIXTURE), options);
  CHECK(report.status == svp::validation::ValidationStatus::unreadable);
  CHECK(!report.errors.empty());
  CHECK(report.errors.front().path == invalid_codes.string());
  CHECK(report.errors.front().message.find(invalid_codes.string()) !=
        std::string::npos);
}

void test_missing_default_resources_reports_every_candidate() {
  TemporaryDirectory temporary("svp-runtime-missing-default");
  const auto executable =
      copy_test_executable(temporary.path() / "prefix" / "bin" / "tool");
  try {
    (void)svp::validation::resolve_default_runtime_resource_paths(executable);
    CHECK(false);
  } catch (const std::runtime_error& error) {
    const std::string message = error.what();
    const auto executable_directory =
        svp::core::resolve_executable(executable).parent_path();
    const auto first =
        (executable_directory / ".." / "share" / "svp").lexically_normal();
    const auto second =
        (executable_directory / ".." / ".." / "share" / "svp")
            .lexically_normal();
    CHECK(message.find("SVP runtime resources could not be located") !=
          std::string::npos);
    CHECK(message.find(first.string()) != std::string::npos);
    CHECK(message.find(
              (first / "registries" / "validation-codes.json").string()) !=
          std::string::npos);
    CHECK(message.find(second.string()) != std::string::npos);
    CHECK(message.find(
              (second / "registries" / "validation-codes.json").string()) !=
          std::string::npos);
    CHECK(message.find("--validation-codes <path>") != std::string::npos);
  }
}

void test_default_discovery_is_cwd_independent() {
  TemporaryDirectory temporary("svp-runtime-unrelated-cwd");
  CurrentDirectoryGuard guard;
  std::filesystem::current_path(temporary.path());
  const auto report = svp::validation::validate_package(
      std::filesystem::path(SVP_VALID_FIXTURE), {});
  CHECK(report.status != svp::validation::ValidationStatus::unreadable);
}

void test_staged_resources_are_complete_and_byte_identical() {
  const std::filesystem::path source_root(SVP_SOURCE_DIR);
  const std::filesystem::path staged_root(SVP_RUNTIME_RESOURCE_DIR);
  for (const auto& directory : {"registries", "schemas"}) {
    const auto source = source_root / "spec" / directory;
    const auto staged = staged_root / directory;
    const auto source_files = relative_files(source);
    const auto staged_files = relative_files(staged);
    CHECK(source_files == staged_files);
    for (const auto& relative : source_files) {
      CHECK(read_bytes(source / relative) == read_bytes(staged / relative));
    }
  }
}

// Every registry and schema a validation source names, as "<directory>/<file>".
std::set<std::string> spec_files_named_in_sources() {
  const std::filesystem::path source_root(SVP_SOURCE_DIR);
  std::string sources;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(
           source_root / "packages" / "svp-validation" / "src")) {
    if (entry.is_regular_file()) {
      sources += read_bytes(entry.path());
    }
  }
  std::set<std::string> named;
  for (const std::string directory : {"registries", "schemas"}) {
    for (const auto& file : relative_files(source_root / "spec" / directory)) {
      if (sources.find('"' + file.string() + '"') != std::string::npos) {
        named.insert(directory + "/" + file.string());
      }
    }
  }
  return named;
}

bool blames_embedded_sidecar(const svp::validation::ValidationReport& report) {
  return std::any_of(report.errors.begin(), report.errors.end(), [](const auto& finding) {
    return finding.code == svp::validation::kCodeIsoBmffEmbeddedSvpiInvalid;
  });
}

bool has_error(const svp::validation::ValidationReport& report, std::string_view code,
               const std::filesystem::path& path) {
  return std::any_of(report.errors.begin(), report.errors.end(), [&](const auto& finding) {
    return finding.code == code && finding.path == path.string();
  });
}

// An incomplete installation is named as such for a package, a sidecar and a
// sidecar embedded in a media file alike, never reported as a defect of them.
void test_every_file_the_validator_reads_is_required() {
  using namespace svp::validation;
  TemporaryDirectory temporary("svp-runtime-required-files");
  const auto root = temporary.path() / "prefix" / "share" / "svp";
  const auto executable = copy_test_executable(temporary.path() / "prefix" / "bin" / "tool");
  const auto sidecar = temporary.path() / "fixture.svpi";
  std::filesystem::copy_file(SVP_VALID_FIXTURE, sidecar);
  const auto media = temporary.path() / "media.mp4";
  const auto embedded = temporary.path() / "embedded.mp4";
  test::write_test_container(media);
  CHECK(svp::package::embed_svpi_in_iso_bmff(media, sidecar, embedded).success);
  copy_runtime_resources(root);
  const auto codes = root / "registries" / "validation-codes.json";

  const auto named = spec_files_named_in_sources();
  CHECK(!named.empty());
  for (const std::string& name : named) {
    const auto missing = root / name;
    const auto kept = temporary.path() / "kept.json";
    std::filesystem::rename(missing, kept);
    if (missing == codes) {
      std::filesystem::rename(kept, missing);
      continue;  // Without the codes no finding can be made at all.
    }
    const auto code = name.starts_with("schemas/") ? kTempCodeSchemaUnreadable
                                                   : kTempCodeRegistryUnreadable;
    for (const auto& report :
         {validate_package(SVP_VALID_FIXTURE, {.validation_codes_path = codes}),
          validate_svpi_package(sidecar, {.validation_codes_path = codes}),
          validate_embedded_svpi_transport(embedded, {.validation_codes_path = codes})}) {
      if (report.status != ValidationStatus::unreadable ||
          report.core_status != ValidationStatus::unreadable ||
          !has_error(report, code, missing) || blames_embedded_sidecar(report)) {
        std::cerr << name << " is read but not required\n";
        CHECK(false);
      }
    }
    bool refused = false;
    try {
      (void)resolve_default_runtime_resource_paths(executable);
    } catch (const std::runtime_error&) {
      refused = true;
    }
    CHECK(refused);
    std::filesystem::rename(kept, missing);
  }
}

}  // namespace

int main() {
  test_installed_layout_and_symlink_resolution();
  test_multi_configuration_layout();
  test_incomplete_first_candidate_falls_back_to_complete_second();
  test_explicit_override_precedence_and_derivation();
  test_explicit_root_precedence();
  test_invalid_explicit_override_does_not_fall_back();
  test_missing_default_resources_reports_every_candidate();
  test_default_discovery_is_cwd_independent();
  test_staged_resources_are_complete_and_byte_identical();
  test_every_file_the_validator_reads_is_required();
  return 0;
}
