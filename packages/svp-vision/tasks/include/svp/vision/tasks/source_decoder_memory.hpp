#pragma once

// What one ffmpeg decode of the source adds to a task's estimated peak
// memory (admission, plan §3.5). The decoder is a child process, so it is not
// part of the runtime's own resident size and has to be counted beside it.
//
// The decoder holds frames of the source's own size, whatever raster it
// scales them to: the codec's reference frames and those each of its threads
// works on. So its memory follows the source's pixels, and the estimate is
//
//   decoder MiB = fixed + bytes_per_pixel x source width x source height
//
// Peak RSS in MiB of one window decode (-ss, fps and scale to rgb24, the
// pinned ffmpeg, /usr/bin/time -l, 16 GB Apple Silicon Mac) at 16 threads, the
// most ffmpeg chooses by itself and so the most any Mac uses:
//
//   source                           160x90  320x180  640x360  1280x720
//   H.264 4:2:2 10-bit, 16 refs          29       38       70       186
//
//   source                        1920x1080  3840x2160
//   H.264 4:2:0 8-bit               141-157        503
//   H.264 4:2:2 10-bit                  272        949
//   HEVC 4:2:0 10-bit                              971
//   HEVC 4:2:2 10-bit                              952
//   ProRes 4:2:2 HQ                                771
//   AV1 4:2:0 10-bit                               561
//   VP9 4:2:0 8-bit                                308
//
// The fixed part is the smallest source's, rounded up; the cost per pixel is
// the smallest multiple of 16 that then covers every measurement. The stream
// with 16 reference frames sets it, so a 4K estimate (1,424 MiB) is about half
// above the largest 4K measurement. That errs toward running fewer tasks at
// once, never toward more memory than a Mac has. Nothing here knows the
// source's pixel format; one with more than 4 bytes a pixel (4:4:4 above 8
// bits) can exceed the estimate, which the admission reserve covers
// (svp/exec/worker/admission.hpp).

#include <cstdint>

namespace svp::vision::tasks {

inline constexpr std::uint64_t kSourceDecoderFixedMb = 32;
inline constexpr std::uint64_t kSourceDecoderBytesPerPixel = 176;

// The estimated peak memory, in MiB, of one decoder of a source whose stored
// frames are `width` x `height`. Throws std::invalid_argument when either is
// not positive: an unknown size has no estimate.
[[nodiscard]] std::uint64_t source_decoder_estimated_peak_mb(int width, int height);

}  // namespace svp::vision::tasks
