#pragma once

// State names of the tasks that feed the timeline task (color, frame_scan)
// and of the timeline task itself, shared with the entities task that replays
// the frame plan.

namespace svp::builder::engine::timeline_state {

// The color frames, as canonical_frames_codec.hpp encodes them.
inline constexpr const char* kColorFramesIndex = "color_frames_index";
inline constexpr const char* kColorFramePixels = "color_frame_pixels";
// shot_detection_to_json of the frame scan's shots.
inline constexpr const char* kShotDetection = "shot_detection";
// {"purpose", "timestamps_us"}: the frames the timeline task added to the
// frame plan (FrameCatalog::extend_plan), which every later copy of the plan
// adds before replaying registrations.
inline constexpr const char* kFramePlanExtension = "frame_plan_extension";

}  // namespace svp::builder::engine::timeline_state
