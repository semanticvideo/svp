#pragma once

#include "svp/audio/audio_extraction_executor.hpp"

#include <nlohmann/json_fwd.hpp>

#include <filesystem>

namespace svp::audio {

// Measures every extracted original stream and stages signal_health.jsonl and
// signal_health_summary.json (Section 10.7). A source without audio stages
// both files with no streams.
[[nodiscard]] AudioDerivedArtifactRun stage_signal_health_artifact(
    const AudioExtractionPlan& plan, const std::filesystem::path& staging_root);

// The Section 10.7 processor record, with the detector policy it ran under.
[[nodiscard]] nlohmann::json signal_health_processor_record(
    const AudioExtractionPlan& plan, const AudioExtractionRun& run);

}  // namespace svp::audio
