#pragma once

#include "svp/exec/frame_stream.hpp"

#include <optional>
#include <utility>

namespace svp::exec::worker::detail {

// Returns `first`, a frame already read from `rest`, then reads `rest`: a
// connection's first frame can decide who serves it and still reach them.
class ReplayFrameReader final : public FrameReader {
 public:
  ReplayFrameReader(Frame first, FrameReader& rest) : first_(std::move(first)), rest_(rest) {}

  [[nodiscard]] std::optional<Frame> read() override {
    if (first_) {
      std::optional<Frame> frame = std::move(first_);
      first_.reset();
      return frame;
    }
    return rest_.read();
  }

 private:
  std::optional<Frame> first_;
  FrameReader& rest_;
};

}  // namespace svp::exec::worker::detail
