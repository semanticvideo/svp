#include "svp/vision/tasks/source_decoder_memory.hpp"

#include <stdexcept>

namespace svp::vision::tasks {
namespace {

constexpr std::uint64_t kBytesPerMiB = 1024 * 1024;

}  // namespace

std::uint64_t source_decoder_estimated_peak_mb(int width, int height) {
  if (width <= 0 || height <= 0) {
    throw std::invalid_argument("a source decoder's memory needs the source's frame size");
  }
  const std::uint64_t bytes = static_cast<std::uint64_t>(width) *
                              static_cast<std::uint64_t>(height) * kSourceDecoderBytesPerPixel;
  return kSourceDecoderFixedMb + (bytes + kBytesPerMiB - 1) / kBytesPerMiB;
}

}  // namespace svp::vision::tasks
