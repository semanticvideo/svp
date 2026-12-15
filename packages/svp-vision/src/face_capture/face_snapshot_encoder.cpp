#include "svp/vision/face_capture/face_snapshot_encoder.hpp"

#include "../piped_process.hpp"
#include "jpeg_stream.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <exception>
#include <stdexcept>
#include <string>

namespace svp::vision::face_capture {
namespace {

constexpr std::size_t kPictureBytes =
    static_cast<std::size_t>(kSnapshotEdgePx) * kSnapshotEdgePx * 3;

std::vector<std::string> encoder_arguments() {
  const std::string edge = std::to_string(kSnapshotEdgePx);
  // Bit-exact output carries no encoder name. One thread, so that a picture
  // is cut into the same slices on a Mac of any size.
  return {"-nostdin", "-v", "error",
          "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", edge + "x" + edge, "-r", "1",
          "-i", "pipe:0",
          "-c:v", "mjpeg", "-q:v", std::to_string(kSnapshotQualityScale),
          "-pix_fmt", std::string(kSnapshotPixelFormat), "-threads", "1",
          "-flags", "+bitexact", "-fflags", "+bitexact",
          "-f", "image2pipe", "pipe:1"};
}

PipedProcessResult run_encoder(const std::filesystem::path& ffmpeg_path,
                               std::span<const std::vector<std::uint8_t>> pictures_rgb) {
  const std::vector<std::span<const std::uint8_t>> pieces(pictures_rgb.begin(),
                                                          pictures_rgb.end());
  PipedProcessResult result;
  try {
    result = run_piped_process(ffmpeg_path, encoder_arguments(), pieces);
  } catch (const std::exception& error) {
    throw FaceCaptureError("face snapshots cannot be encoded: " + std::string(error.what()));
  }
  if (result.exit_code != 0) {
    throw FaceCaptureError("face snapshots cannot be encoded: " + ffmpeg_path.string() +
                           " ended with " + std::to_string(result.exit_code) + ": " +
                           result.errors);
  }
  return result;
}

}  // namespace

std::vector<std::vector<std::uint8_t>> encode_face_snapshots(
    const std::filesystem::path& ffmpeg_path,
    std::span<const std::vector<std::uint8_t>> pictures_rgb) {
  if (pictures_rgb.empty()) return {};
  for (const auto& picture : pictures_rgb) {
    if (picture.size() != kPictureBytes) {
      throw std::invalid_argument("a face snapshot has the wrong number of pixels");
    }
  }
  const PipedProcessResult result = run_encoder(ffmpeg_path, pictures_rgb);
  const auto files = split_jpeg_stream(result.output);
  if (files.size() != pictures_rgb.size()) {
    throw FaceCaptureError("the picture encoder returned " + std::to_string(files.size()) +
                           " of " + std::to_string(pictures_rgb.size()) + " face snapshots");
  }
  std::vector<std::vector<std::uint8_t>> jpegs;
  for (const auto& file : files) {
    if (file.size() > kMaxSnapshotBytes) {
      throw FaceCaptureError("a face snapshot of " + std::to_string(file.size()) +
                             " bytes exceeds the limit of " +
                             std::to_string(kMaxSnapshotBytes));
    }
    jpegs.emplace_back(file.begin(), file.end());
  }
  return jpegs;
}

}  // namespace svp::vision::face_capture
