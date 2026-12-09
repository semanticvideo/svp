#include "embedding_interrupt.hpp"

#include "build_interrupt.hpp"

#include "svp/exec/journal_layout.hpp"

#include <string>

namespace svp::builder::detail {

bool stop_before_embedding(const svp::exec::CancellationToken& cancellation,
                           EmbedStepJournal& journal, EmbeddedTransportBuildResult& result) {
  if (!cancellation.requested()) {
    return false;
  }
  journal.keep_interrupted();
  result.success = false;
  result.pipeline_failure = BuildPipelineFailure::cancelled;
  result.pipeline_exit_code = cancelled_build_exit_code();
  result.error_message = "interrupted before the embedding; the recovery journal is kept at " +
                         svp::exec::journal_layout_for(result.output_path).root.string() +
                         " for --resume";
  return true;
}

}  // namespace svp::builder::detail
