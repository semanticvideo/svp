#include "package_final_stages.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/package/package_writer.hpp"
#include "svp/package/validation_report_storage.hpp"
#include "svp/validation/report_json.hpp"
#include "svp/validation/validator.hpp"

#include <cassert>
#include <csignal>
#include <fstream>
#include <iostream>
#include <sys/resource.h>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;
using namespace svp::builder;

std::string bytes(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  assert(file);
  return {std::istreambuf_iterator<char>(file), {}};
}

// Test fixtures contain only text and repeated bytes. Mask just the ZIP
// APPNOTE DOS time/date fields if the two writes straddle a clock tick.
std::string without_dates(std::string data, std::size_t entries) {
  constexpr auto local_time = 10, central_time = 12, dos_date_time_bytes = 4;
  for (const auto& [signature, offset] :
       {std::pair{"PK\003\004", local_time}, std::pair{"PK\001\002", central_time}}) {
    std::size_t count = 0;
    for (auto at = data.find(signature); at != std::string::npos;
         at = data.find(signature, at + 1)) {
      data.replace(at + offset, dos_date_time_bytes, dos_date_time_bytes, '\0');
      ++count;
    }
    assert(count == entries);
  }
  return data;
}

struct Observer : BuildProgressSink {
  fs::path output;
  std::string previous;
  bool published = false;
  std::size_t validations = 0;

  void emit(const ProgressEvent& event) override {
    if (event.stage_id == ProgressStageId::repackage &&
        event.kind == ProgressEventKind::stage_completed) {
      published = true;
    }
    if (published) {
      assert(svp::package::read_package_entry(output, svp::package::kValidationReportEntry).has_value());
    } else if (previous.empty()) {
      assert(!fs::exists(output));
    } else {
      assert(bytes(output) == previous);
    }
    if (event.stage_id == ProgressStageId::validate &&
        event.kind == ProgressEventKind::stage_started) ++validations;
  }
};

// What the draft's validation decided; the fixture's draft is always invalid.
enum class DraftVerdict { passed, failed };

void exercise(bool replace, bool resume, bool output_in_staging = false,
              DraftVerdict verdict = DraftVerdict::passed) {
  auto pattern = (fs::temp_directory_path() / "publication-XXXXXX").string();
  assert(::mkdtemp(pattern.data()));
  const fs::path root(pattern), staging = root / "staging";
  const fs::path journal = (output_in_staging ? staging : root) / "journal";
  fs::create_directories(journal);
  fs::create_directories(staging / "spatial");
  fs::create_directories(staging / "provenance");
  fs::create_directories(staging / "text" / "nested");
  // Stored suffix exceeds stdio buffering so a size limit interrupts
  // zip_close after it has already started writing the replacement.
  constexpr std::size_t suffix_bytes = BUFSIZ * 128;
  std::ofstream(staging / "spatial" / "data.svpdz") << std::string(suffix_bytes, 's');
  std::ofstream(staging / "text" / "nested" / "data.json") << "{}";
  std::ofstream(staging / "provenance" / "before") << "prefix";
  std::ofstream(staging / "provenance" / "z-last") << "suffix";
  std::ofstream(root / "input.mov") << "original video";
  Observer observer;
  observer.output = (output_in_staging ? staging / "nested" : root) / "output.svp";
  if (replace) {
    observer.previous = "previous completed package";
    std::ofstream(observer.output) << observer.previous;
  }

  BuildPipelineOptions options;
  options.output_path = observer.output;
  options.source_path = (root / "input.mov").string();
  nlohmann::json output;
  const nlohmann::json manifest = {{"package_id", "test"}};
  BuildPipelineContext context{options, {}, {}, staging, {}, false, output, {}, observer};
  {
    PackageDraft draft(journal);
    auto validation = run_package_validation_stage(context, manifest, draft);
    assert(validation.package_written && validation.validation_report_stored);
    assert(!validation.draft_validator_passes && validation.validator_exit_code != 0);
    const auto draft_path = draft.path();
    const auto draft_directory = draft_path.parent_path();
    if (output_in_staging) {
      assert(draft_directory.parent_path() == observer.output.parent_path());
    }
    assert(draft.path().extension() == ".svp" && draft.path().filename().string().starts_with("."));
    assert(fs::status(draft.path().parent_path()).permissions() == fs::perms::owner_all);
    const auto media = svp::package::read_package_entry(draft.path(), "media/original/source_000.mov");
    assert(media.has_value() && media.value() == bytes(options.source_path));
    assert(!svp::package::read_package_entry(draft.path(), svp::package::kValidationReportEntry).has_value());
    // Deliberately incomplete fixture. The real validator must see invalid
    // package contents, not reject the private file as unreadable.
    assert(validation.validation_report_json.at("status") == "invalid");
    assert(validation.validation_report_json == nlohmann::json(svp::validation::validate_package(draft.path(), {})));
    const auto reference = root / "full.svp";
    assert(svp::package::write_package_skeleton(
        reference, staging, options.source_path, manifest,
        {.staging_excluded_directory = draft_directory}));

    if (verdict == DraftVerdict::failed) {
      // The write stage refuses the failed draft: the destination is left
      // exactly as it was (the observer checks every event) and the draft
      // is discarded.
      const auto refused = run_package_write_stage(context, manifest, validation, draft);
      assert(refused.publication_refused && !refused.package_written &&
             !refused.validator_passes);
      assert(refused.validator_exit_code == validation.validator_exit_code);
      assert(!observer.published && observer.validations == 1);
      assert(!fs::exists(draft_directory));
      if (replace) {
        assert(bytes(observer.output) == observer.previous);
      } else {
        assert(!fs::exists(observer.output));
      }
      const auto round_trip = package_stage_result_from_json(
          package_stage_result_to_json(refused), options);
      assert(round_trip.publication_refused && !round_trip.draft_validator_passes);
      fs::remove_all(root);
      return;
    }
    // The publication mechanics below need a draft the gate lets through.
    validation.draft_validator_passes = true;

    if (resume) {
      // No draft survives in process memory on journal replay.
      fs::remove(draft.path());
    } else if (replace) {
      const auto saved = bytes(draft.path());
      rlimit limit{};
      assert(getrlimit(RLIMIT_FSIZE, &limit) == 0);
      auto limited = limit;
      limited.rlim_cur = suffix_bytes / 2;
      auto original = std::signal(SIGXFSZ, SIG_IGN);
      assert(setrlimit(RLIMIT_FSIZE, &limited) == 0);
      const auto failed = run_package_write_stage(context, manifest, validation, draft);
      assert(setrlimit(RLIMIT_FSIZE, &limit) == 0);
      std::signal(SIGXFSZ, original);
      assert(!failed.package_written && bytes(draft.path()) == saved);
      assert(bytes(observer.output) == observer.previous);
      assert(std::distance(fs::directory_iterator(draft.path().parent_path()), {}) == 1);
    }

    PackageDraft restored(journal);
    const auto result = run_package_write_stage(context, manifest, validation, resume ? restored : draft);
    assert(result.package_written && observer.published && observer.validations == 2);
    assert(!fs::exists(draft_path));
    if (!resume) assert(!fs::exists(draft_directory));
    assert(result.validation_report_json == nlohmann::json(svp::validation::validate_package(observer.output, {})));
    auto layout = svp::package::read_package_layout(reference);
    assert(layout.has_value());
    const auto published = svp::package::read_package_layout(observer.output);
    assert(published.has_value());
    for (const auto& entry : published.value().entries) {
      assert(entry.find(draft_directory.filename().string()) == std::string::npos);
    }
    const auto size = layout.value().entries.size();
    const auto actual = bytes(observer.output), expected = bytes(reference);
    assert(without_dates(actual, size) == without_dates(expected, size));
    std::cout << "full rewrite comparison passed, exact bytes including dates: "
              << (actual == expected) << '\n';
  }
  assert(fs::is_empty(journal));
  fs::remove_all(root);
}

}  // namespace

int main() {
  exercise(false, false);
  exercise(true, false);
  exercise(false, true);
  exercise(false, false, true);
  exercise(false, false, false, DraftVerdict::failed);
  exercise(true, false, false, DraftVerdict::failed);
}
