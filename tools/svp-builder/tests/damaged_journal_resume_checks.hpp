#pragma once

// A resume past a damaged journal output leaves the staging an uninterrupted
// build leaves. Several tasks add to the same staged file (the embedding join
// adds its processor records to the ones the entities stage composed, and its
// references to the scenes the color stage wrote), so the damaged task alone
// running again would drop what the later tasks added.
//
// Runs whole builds through BuildPipeline over a decodable clip
// (real_media_fixture.hpp).

#include "fake_embedding_generator.hpp"
#include "model_cache_test_fixture.hpp"
#include "real_media_fixture.hpp"

#include "engine/stage_task_plan.hpp"

#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/build_progress.hpp"
#include "svp/exec/recovery_journal.hpp"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>

namespace svp::builder::test {
namespace damaged_resume {

namespace fs = std::filesystem;
using StagedFiles = std::map<std::string, std::string>;
using Stages = std::set<ProgressStageId>;

inline void require(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAILED: " << what << "\n";
    std::abort();
  }
}

// The stages a build ran.
class StageRecorder final : public BuildProgressSink {
 public:
  void emit(const ProgressEvent& event) override {
    const std::lock_guard lock(mutex_);
    if (event.kind == ProgressEventKind::stage_started) started_.insert(event.stage_id);
  }
  [[nodiscard]] Stages started() const {
    const std::lock_guard lock(mutex_);
    return started_;
  }

 private:
  mutable std::mutex mutex_;
  Stages started_;
};

// Every staged file but those that record when they were written: the index,
// the manifest and the validation report, which the tasks after the join make
// from all the others.
inline StagedFiles staged_files(const fs::path& staging) {
  StagedFiles files;
  for (const auto& entry : fs::recursive_directory_iterator(staging)) {
    const std::string path = fs::relative(entry.path(), staging).generic_string();
    if (!entry.is_regular_file() || path == "manifest.json" || path.starts_with("index/") ||
        path == "provenance/validation.json") {
      continue;
    }
    std::ifstream input(entry.path(), std::ios::binary);
    files.emplace(path, std::string{std::istreambuf_iterator<char>(input),
                                    std::istreambuf_iterator<char>()});
  }
  return files;
}

// Replaces the bytes of one journaled output of `task` with others of the
// same length.
inline void damage_output(const fs::path& output, engine::StageTaskKind task) {
  const std::string task_id(engine::stage_task_id(task));
  fs::path blob;
  {
    const svp::exec::RecoveryJournal journal = svp::exec::RecoveryJournal::open(output);
    const auto committed = journal.committed_task(task_id);
    require(committed.has_value() && !committed->artifacts.empty(), task_id + " is committed");
    // The result record, which names the task, so no other task shares it.
    blob = committed->artifacts.front().path;
  }
  const std::uintmax_t size = fs::file_size(blob);
  fs::permissions(blob, fs::perms::owner_write, fs::perm_options::add);
  std::ofstream(blob, std::ios::binary | std::ios::trunc)
      << std::string(static_cast<std::size_t>(size), 'x');
}

inline void require_same_files(const StagedFiles& actual, const StagedFiles& expected,
                               const std::string& what) {
  for (const auto& [path, bytes] : expected) {
    const auto found = actual.find(path);
    require(found != actual.end(), what + " lost " + path);
    require(found->second == bytes, what + " changed " + path + ":\n" + found->second +
                                        "\ninstead of:\n" + bytes);
  }
  require(actual.size() == expected.size(), what + " staged a file of its own");
}

}  // namespace damaged_resume

inline void test_resume_past_damage_equals_an_uninterrupted_build(const RealMedia& media) {
  using namespace damaged_resume;
  using Stage = ProgressStageId;
  const fs::path dir = fs::temp_directory_path() / "svp_damaged_journal_resume";
  fs::remove_all(dir);
  fs::create_directories(dir);

  BuildPipelineOptions options;
  options.source_path = media.clip.string();
  options.ffprobe_path = media.ffprobe.string();
  options.ffmpeg_path = media.ffmpeg.string();
  options.output_path = dir / "output.svp";
  options.staging_dir = dir / "staging";
  options.model_cache_dir = write_embedding_model_cache(dir / "model-cache");
  options.embedding_generator = generate_fake_embeddings;
  options.stop_after = BuildStage::package_skeleton;
  options.force_single_speaker = true;
  const auto build = [&options] {
    const auto stages = std::make_shared<StageRecorder>();
    options.progress_sink = stages;
    const BuildPipelineResult result = BuildPipeline{}.run(options);
    // The strict validator refuses a package of synthetic media, which keeps
    // the journal with every task committed.
    require(result.failure == BuildPipelineFailure::none && result.exit_code != 0,
            "the build ran to its verdict: " + result.error_message);
    return stages->started();
  };

  (void)build();
  const StagedFiles uninterrupted = staged_files(options.staging_dir);
  // What makes the two damaged cases telling: the join added to both files.
  require(uninterrupted.at("provenance/processors.jsonl").find("_embedding_") !=
              std::string::npos,
          "the join added its processor records");
  require(uninterrupted.at("timeline/scenes.jsonl").find("visual_embedding_ref") !=
              std::string::npos,
          "the join added the scenes' references");

  options.journal_mode = RecoveryJournalMode::resume;
  const Stages package_stages{Stage::color, Stage::audio_extract, Stage::entities,
                              Stage::embeddings, Stage::relationships, Stage::index};
  const auto rerun_of = [&package_stages](const Stages& started) {
    Stages rerun;
    for (const Stage stage : package_stages) {
      if (started.contains(stage)) rerun.insert(stage);
    }
    return rerun;
  };

  require(rerun_of(build()).empty(), "an undamaged resume runs no stage again");
  require_same_files(staged_files(options.staging_dir), uninterrupted, "an undamaged resume");

  damage_output(options.output_path, engine::StageTaskKind::entities);
  require(rerun_of(build()) ==
              Stages{Stage::entities, Stage::embeddings, Stage::relationships, Stage::index},
          "damaged entities run again with everything made from them, and nothing else");
  require_same_files(staged_files(options.staging_dir), uninterrupted,
                     "a resume past damaged entities");

  damage_output(options.output_path, engine::StageTaskKind::color);
  require(rerun_of(build()) == package_stages,
          "damaged color runs again with everything made from it");
  require_same_files(staged_files(options.staging_dir), uninterrupted,
                     "a resume past damaged color");

  fs::remove_all(dir);
  std::cout << "  test_resume_past_damage_equals_an_uninterrupted_build passed\n";
}

}  // namespace svp::builder::test
