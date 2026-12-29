#pragma once

#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/color_frame_sampling.hpp"
#include "svp/vision/frame_catalog.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace svp::vision {

using FrameProgressCallback =
    std::function<void(int current, int total)>;

// Number of canonical frames decoded once per build and shared by depth
// generation and the OCR fallback input. Owned here because the frame plan
// must reproduce the same schedule before any stage runs.
inline constexpr int kCanonicalDecodedFrameCount = 5;

// Deterministic seek schedule shared by the canonical and color decodes:
// count timestamps at the midpoints of count equal slices of
// [0, duration - 100 ms end margin). Empty when count or duration is not
// positive.
[[nodiscard]] std::vector<std::int64_t> deterministic_seek_timestamps_us(
    std::int64_t duration_us,
    int count);

// Result of decoding real canonical RGB frames from source media.
//
// This is the shared frame-decoding module used by both the color pipeline
// and the depth generation pipeline.  It owns the decoded pixel buffers so
// callers can feed real frame data to downstream processors (color
// quantization, ONNX depth inference, etc.) without duplicating the
// ffmpeg-based decoding logic.
//
// decoding_attempted  - true when ffmpeg was found and pre-conditions were
//   met (duration known, canonical raster positive).  False means no decode
//   was tried at all.
//
// decoding_succeeded  - true when at least one frame was successfully
//   decoded from the source.  Always false when decoding_attempted is false.
//
// frames_attempted  - how many timestamps were presented to ffmpeg
// frames_decoded    - how many of those produced a full pixel buffer
// frames_missed     - frames_attempted - frames_decoded
struct DecodedCanonicalFrames {
  std::vector<ColorRasterFrame> frames;
  bool decoding_attempted = false;
  bool decoding_succeeded = false;
  int frames_attempted = 0;
  int frames_decoded = 0;
  int frames_missed = 0;
  std::string skipped_reason;
};

// Decode real canonical RGB frames from the source media at deterministic
// timestamps using ffmpeg.  Frames are scaled to the canonical analysis
// raster computed from the MediaIngestPlan.
//
// Individual per-frame decode misses are tolerated: if some timestamps fail
// but at least one frame is decoded the result contains only the
// successfully decoded frames.  decoding_succeeded and the
// frames_decoded/missed counters reflect the actual outcome.
//
// If ffmpeg is not available, if the duration is unknown, or if every
// targeted frame fails, the result is empty with decoding_attempted and
// decoding_succeeded set accordingly.
[[nodiscard]] DecodedCanonicalFrames decode_canonical_frames(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    FrameCatalog* frame_catalog = nullptr);

// Decode frames at a custom resolution using the same deterministic timestamp
// selection as decode_canonical_frames.  Used by OCR generation which needs
// higher-resolution frames than the canonical analysis raster to detect text.
// Bounding boxes from OCR at this resolution can be normalized to canonical
// raster coordinates by the caller.
[[nodiscard]] DecodedCanonicalFrames decode_frames_at_resolution(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    int target_width,
    int target_height,
    int max_frames,
    FrameCatalog* frame_catalog = nullptr,
    const std::string& purpose = kCanonicalFramePurpose,
    FrameProgressCallback on_progress = {});

// True when `ffmpeg_path` names an existing file, or (a bare name) a program
// found on PATH. Every decode below checks this first.
[[nodiscard]] bool ffmpeg_executable_available(
    const std::filesystem::path& ffmpeg_path);

// Decodes the one RGB frame ffmpeg yields after seeking `source_path` to
// `seek_us`, scaled to width x height: the per-frame primitive every decode
// below uses. Empty, with `out_error` set, when ffmpeg yields no full frame
// (a decode miss). `out_source_frame`, when given, receives the source frame
// ffmpeg chose, or nothing when it is not known.
[[nodiscard]] std::vector<Srgb8Pixel> decode_rgb_frame_at(
    const std::filesystem::path& ffmpeg_path,
    const std::filesystem::path& source_path,
    std::int64_t seek_us,
    int width,
    int height,
    std::string& out_error,
    std::optional<SourceFrameId>* out_source_frame = nullptr);

// The video stream's start on the source's own clock, in microseconds: the
// origin of the presentation timeline (RC2 §7).
[[nodiscard]] std::int64_t video_start_us(const media::MediaIngestPlan& plan);

// The frame presented at `pts_us` on the presentation timeline (RC2 §7, the
// time the dense scan and frame records give a source frame), scaled to
// width x height. The seeks above count from the start of the whole file,
// which differs when the video starts after another stream; use these where
// a frame must be exactly the one at a known source time, such as a time
// the dense scan gave. A time between frames finds the first frame after it.
// Decoding starts again from further back only when the seek landed past the
// time, as in a file without an index. `video_start` is video_start_us() of
// the source's plan.
[[nodiscard]] std::vector<Srgb8Pixel> decode_rgb_frame_at_source_time(
    const std::filesystem::path& ffmpeg_path,
    const std::filesystem::path& source_path,
    std::int64_t video_start,
    std::int64_t pts_us,
    int width,
    int height,
    std::string& out_error,
    std::optional<SourceFrameId>* out_source_frame = nullptr);
[[nodiscard]] DecodedCanonicalFrames decode_frames_at_source_times(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    int target_width,
    int target_height,
    const std::vector<std::int64_t>& pts_us,
    FrameCatalog* frame_catalog = nullptr,
    const std::string& purpose = kCanonicalFramePurpose,
    FrameProgressCallback on_progress = {});

// Extract the media duration in microseconds from the MediaIngestPlan.
// Returns 0 if the duration cannot be determined.
[[nodiscard]] std::int64_t compute_media_duration_us(
    const media::MediaIngestPlan& plan);

// Decode frames at a custom resolution at explicit timestamps.
// Used by OCR temporal sampling which computes its own timestamp list.
[[nodiscard]] DecodedCanonicalFrames decode_frames_at_timestamps(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    int target_width,
    int target_height,
    const std::vector<std::int64_t>& timestamps_us,
    FrameCatalog* frame_catalog = nullptr,
    const std::string& purpose = kCanonicalFramePurpose,
    FrameProgressCallback on_progress = {});

// Decode frames at explicit timestamps and invoke on_frame for each decoded
// frame without retaining decoded pixel buffers after the callback returns.
// Metadata counters match decode_frames_at_timestamps.
[[nodiscard]] DecodedCanonicalFrames decode_frames_at_timestamps_streaming(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    int target_width,
    int target_height,
    const std::vector<std::int64_t>& timestamps_us,
    const std::function<void(const ColorRasterFrame&, std::size_t)>& on_frame,
    FrameCatalog* frame_catalog = nullptr,
    const std::string& purpose = kCanonicalFramePurpose);

}  // namespace svp::vision
