#pragma once

// What the coordinator assembles from committed task results once the graph
// has completed (whether the tasks ran now or were restored on --resume).

#include "build_pipeline_internal.hpp"
#include "engine/committed_stage_results.hpp"
#include "engine/stage_task_plan.hpp"

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <vector>

namespace svp::builder::engine {

// The builder foundation JSON: every task's foundation fragment merged in
// graph order (the inventory task's fragment is the ingest plan).
[[nodiscard]] nlohmann::json assemble_foundation_json(
    const std::vector<PlannedStageTask>& tasks, const CommittedStageResults& results);

// The package write task's result (package builds only).
[[nodiscard]] PackageSkeletonStageResult committed_package_result(
    const CommittedStageResults& results, const BuildPipelineOptions& options);

// When the publishing task (package write, or SVPI write) was committed by an
// earlier run, the file it published must still be there with the size it
// recorded; nullopt when it is, otherwise why not.
[[nodiscard]] std::optional<std::string> published_output_problem(
    const std::vector<PlannedStageTask>& tasks, const CommittedStageResults& results,
    const BuildPipelineOptions& options);

// RC2 §20.5.1 decides journal deletion: nullopt when the build's published
// artifact was finalized and passed strict validation (or the build publishes
// nothing: --stop-after), otherwise why not. For interlace create the
// published artifact is the SVPI; for a package build it is the package.
[[nodiscard]] std::optional<std::string> unfinished_publication(
    const BuildStageExecutionPlan& stage_plan,
    const PackageSkeletonStageResult& package_result,
    const std::optional<SvpiPublicationResult>& svpi);

// The message for a kept journal: why, where, and what the next build needs.
[[nodiscard]] std::string kept_journal_note(const std::string& reason,
                                            const std::filesystem::path& journal_root);

// Why the SVPI write publishes nothing, or nullopt when it may publish.
// Semantic sections reach a sidecar only from a package draft that passed
// strict validation, its embedding checks included: a refused draft, or one
// that was never written or validated, is not published in a sidecar either,
// and the destination keeps whatever it held. A sidecar without semantic
// sections needs no package draft.
[[nodiscard]] std::optional<std::string> svpi_refusal_reason(
    bool semantic_content, const PackageSkeletonStageResult& package);

}  // namespace svp::builder::engine
