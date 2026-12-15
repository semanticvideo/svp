#pragma once

#include "svp/blocks/block_writer.hpp"
#include "svp/progress/measurement_file.hpp"
#include "svp/progress/measurement_log.hpp"
#include "svp/progress/measurement_queue.hpp"
#include "svp/vision/visual_entity_window_codec.hpp"

#include <optional>

namespace svp::vision::detail {

// Inline windows use the same encoding as distributed tasks. Hand owned bytes
// to the diagnostic queue so a slow capture disk cannot hold up the fold.
class InlineWindowMeasurement {
 public:
  // `outcome.faces` must be empty: the capture file outlives the build, and
  // faces carry matcher vectors (RC2 §13.5.2).
  void observe(std::size_t index, std::size_t count, const VisualEntityWindowRequest& request,
               const VisualEntityWindowOutcome& outcome) noexcept {
    if (!progress::MeasurementFile::available()) return;
    try {
      if (!queue_) queue_.emplace();
      if (!queue_->available()) return;
      auto encoded = encode_visual_entity_window_outcome(outcome);
      const auto size = encoded.size();
      nlohmann::json receipt{
          {"ordinal", index}, {"count", count},
          {"width", request.frame_width}, {"height", request.frame_height},
          {"requested_us", request.window.timestamps_us},
          {"decoded_us", outcome.decoded_timestamps_us},
          {"missed", outcome.frames_missed}, {"bytes", size}};
      queue_->submit(size, [encoded = std::move(encoded), receipt = std::move(receipt)]() mutable {
        progress::MeasurementFile file;
        if (!file.open()) return false;
        const auto bytes = std::as_bytes(std::span(encoded));
        if (!file.append(bytes)) return false;
        receipt["file"] = file.name();
        receipt["blake3"] = blocks::compute_payload_blake3(bytes.data(), bytes.size());
        const auto message = receipt.dump();
        if (!file.finish()) return false;
        progress::measurement_log("inline_window", message);
        return true;
      });
    } catch (...) {
      if (queue_) queue_->abandon();
    }
  }

  void finish() noexcept {
    if (queue_) queue_->finish();
  }

 private:
  std::optional<progress::MeasurementQueue> queue_;
};

}  // namespace svp::vision::detail
