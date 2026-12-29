#pragma once

// Frames a task added to the locked frame plan (FrameCatalog::extend_plan),
// as the state that carries them to later copies of the plan.

#include "svp/vision/frame_catalog.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace svp::builder::engine {

[[nodiscard]] nlohmann::json frame_plan_extension_to_json(
    const std::vector<std::int64_t>& timestamps_us, const std::string& purpose);

// Adds the extension to `catalog`, a copy of the same locked plan. Throws
// nlohmann::json::exception when `extension` is malformed.
void apply_frame_plan_extension(svp::vision::FrameCatalog& catalog,
                                const nlohmann::json& extension);

}  // namespace svp::builder::engine
