#pragma once

// The recovery journal of an embedded SVPI build (RC2 section 20.4).
//
// An embedded SVPI build takes `<output>-journal/` when it starts and holds
// it, with `<output>-journal/locks/build.lock`, until the output is written,
// so no other build of the same output can start while it runs. The journal
// records one task, the embed step. The SVPI the build embeds is built first,
// as a journaled build of its own, in the working folder beside the output
// (`<output>-embedding/`), whose journal lives there too. --resume reopens
// this journal and then resumes the SVPI build, or, once the SVPI is built,
// runs only the embedding again.

#include "svp/builder/interlace.hpp"
#include "svp/exec/recovery_journal.hpp"

#include <filesystem>
#include <string_view>

namespace svp::builder::detail {

// The one task an embedded build's journal records.
inline constexpr std::string_view kEmbedStepTaskId = "embedded_svpi.transport_embed";
inline constexpr std::string_view kEmbedStepTaskType = "transport_embed";

class EmbedStepJournal {
 public:
  // A new build: creates the journal and holds its build lock. `mode` is
  // require_new (refused while a journal exists) or fresh (an existing
  // journal not in use is deleted first). Throws engine::RecoveryJournalBlocked
  // when a journal blocks it and svp::exec::JournalError when it cannot be
  // created.
  [[nodiscard]] static EmbedStepJournal begin(const std::filesystem::path& output_path,
                                              RecoveryJournalMode mode);

  // --resume: opens the journal and holds its build lock. Throws
  // engine::RecoveryJournalBlocked when there is none, another build holds
  // it, or it is not an embedded SVPI build's journal.
  [[nodiscard]] static EmbedStepJournal resume(const std::filesystem::path& output_path);

  // The output was written and validated: deletes the journal.
  void finish();
  // The build failed: marks the journal failed and keeps it for --resume.
  void keep_failed();
  // The build was interrupted: marks the journal interrupted and keeps it for
  // --resume.
  void keep_interrupted();

 private:
  explicit EmbedStepJournal(svp::exec::RecoveryJournal journal);

  svp::exec::RecoveryJournal journal_;
};

}  // namespace svp::builder::detail
