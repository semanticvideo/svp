#pragma once

// The faces of one tracking window: analyzes each face frame as it is
// decoded, so only one is held at a time, and encodes the pictures in
// batches.

#include "svp/vision/decoder_frame_time.hpp"
#include "svp/vision/face_capture/face_geometry.hpp"
#include "svp/vision/face_capture/face_models.hpp"
#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace svp::vision::face_capture {

// What a window needs to know to capture faces. Its face samples are the
// window's outputs 0, stride, 2 x stride, ... (face_sampling.hpp).
struct FaceWindowRequest {
  FrameSize source_display;
  FrameSize face_frame;
  std::size_t stride = 1;
  std::size_t sample_count = 0;

  bool operator==(const FaceWindowRequest&) const = default;
};

// Pictures waiting to be encoded. A batch is 50 MB of pixels, which bounds a
// crowded window's memory, and holds every face of an ordinary window, so
// that starts the encoder once. A picture's bytes do not depend on its batch.
inline constexpr std::size_t kPicturesPerBatch = 256;

class FaceWindowCapture {
 public:
  // `models` must outlive the capture; pictures are encoded with
  // `ffmpeg_path`. Throws std::invalid_argument when the
  // samples do not fit in `window_timestamps_us`.
  FaceWindowCapture(const FaceModels& models, const FaceWindowRequest& request,
                    std::span<const std::int64_t> window_timestamps_us,
                    std::filesystem::path ffmpeg_path);

  // Takes the next decoded face frame, packed 8-bit RGB. Throws
  // FaceCaptureError when a model or the encoder fails.
  void examine(std::span<const std::uint8_t> rgb);

  // Call once, last, with the decoder's time of each examined frame, in
  // order. Throws FaceCaptureError when the encoder fails.
  [[nodiscard]] FaceWindowOutcome finish(std::span<const std::optional<DecoderFrameTime>> times);

 private:
  // Where a waiting picture goes.
  struct FacePosition {
    std::size_t sample = 0;
    std::size_t face = 0;
  };

  void encode_waiting_pictures();

  const FaceModels& models_;
  FaceWindowRequest request_;
  std::vector<std::int64_t> sample_times_us_;
  std::filesystem::path ffmpeg_path_;
  FaceWindowOutcome outcome_;
  std::vector<std::vector<std::uint8_t>> waiting_rgb_;
  // Parallel to waiting_rgb_.
  std::vector<FacePosition> waiting_for_;
};

}  // namespace svp::vision::face_capture
