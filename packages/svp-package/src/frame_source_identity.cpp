#include "svp/package/frame_source_identity.hpp"

#include "svp/media/rational.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace svp::package {

nlohmann::json frame_source_identity(const svp::vision::FrameCatalogEntry& entry,
                                     const svp::media::MediaIngestPlan& plan) {
  struct SourceFrame {
    svp::vision::SourceFrameTime time;
    std::set<std::string> sampled_by;
  };
  // One stream has one timebase, so its pts identifies a frame.
  std::map<std::int64_t, SourceFrame> by_pts;
  for (const svp::vision::FrameSource& source : entry.sources) {
    const auto time =
        svp::vision::source_frame_time(source.time, plan.probe, plan.primary_video_stream);
    if (!time) continue;
    SourceFrame& frame = by_pts[time->pts];
    frame.time = *time;
    frame.sampled_by.insert(source.purpose);
  }
  nlohmann::json frames = nlohmann::json::array();
  for (const auto& [pts, frame] : by_pts) {
    frames.push_back({{"pts", pts},
                      {"timebase", svp::media::format_rational(frame.time.timebase)},
                      {"pts_us", frame.time.pts_us},
                      {"sampled_by", frame.sampled_by}});
  }
  return {{"version", kFrameSourceIdentityVersion},
          {"pts_us_basis", kFramePtsBasisRequested},
          {"source_frames", std::move(frames)}};
}

}  // namespace svp::package
