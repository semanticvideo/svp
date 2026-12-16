#include "engine/frame_catalog_delta.hpp"

#include <string>
#include <utility>

namespace svp::builder::engine {

nlohmann::json frame_catalog_delta(const svp::vision::FrameCatalog& after) {
  nlohmann::json delta = nlohmann::json::array();
  for (const svp::vision::FrameCatalogEntry& entry : after.entries()) {
    nlohmann::json sources = nlohmann::json::array();
    for (const svp::vision::FrameSource& source : entry.sources) {
      sources.push_back({{"decoder_time", svp::vision::decoder_frame_time_to_json(source.time)},
                         {"purpose", source.purpose}});
    }
    delta.push_back({{"keyframe", entry.keyframe},
                     {"purposes", entry.purposes},
                     {"sources", std::move(sources)},
                     {"timestamp_us", entry.timestamp_us}});
  }
  return delta;
}

void apply_frame_catalog_delta(svp::vision::FrameCatalog& catalog,
                               const nlohmann::json& delta) {
  for (const nlohmann::json& frame : delta) {
    const auto timestamp_us = frame.at("timestamp_us").get<std::int64_t>();
    const bool keyframe = frame.at("keyframe").get<bool>();
    for (const nlohmann::json& purpose : frame.at("purposes")) {
      static_cast<void>(
          catalog.register_frame(timestamp_us, purpose.get<std::string>(), keyframe));
    }
    for (const nlohmann::json& source : frame.at("sources")) {
      static_cast<void>(catalog.register_frame(
          timestamp_us, source.at("purpose").get<std::string>(), keyframe,
          svp::vision::decoder_frame_time_from_json(source.at("decoder_time"))));
    }
  }
}

}  // namespace svp::builder::engine
