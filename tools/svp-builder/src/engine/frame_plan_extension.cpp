#include "engine/frame_plan_extension.hpp"

namespace svp::builder::engine {

nlohmann::json frame_plan_extension_to_json(const std::vector<std::int64_t>& timestamps_us,
                                            const std::string& purpose) {
  return {{"purpose", purpose}, {"timestamps_us", timestamps_us}};
}

void apply_frame_plan_extension(svp::vision::FrameCatalog& catalog,
                                const nlohmann::json& extension) {
  catalog.extend_plan(extension.at("timestamps_us").get<std::vector<std::int64_t>>(),
                      extension.at("purpose").get<std::string>());
}

}  // namespace svp::builder::engine
