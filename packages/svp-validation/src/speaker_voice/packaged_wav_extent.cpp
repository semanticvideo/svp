#include "speaker_voice/packaged_wav_extent.hpp"

#include "zip_entry_reader.hpp"

#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>

namespace svp::validation::speaker_voice {
namespace {

// RIFF/WAVE layout: a 12-byte file header, then chunks of an 8-byte header
// and an even-padded body. The PCM format body starts with 16 bytes.
constexpr std::size_t kRiffHeaderBytes = 12;
constexpr std::size_t kChunkHeaderBytes = 8;
constexpr std::size_t kPcmFormatBytes = 16;
constexpr std::uint32_t kPcmFormatTag = 1;
constexpr std::uint32_t kMonoChannels = 1;
constexpr std::uint32_t kBitsPerSample = 16;
constexpr std::uint32_t kBytesPerSample = kBitsPerSample / 8;

template <std::size_t Size>
std::array<std::byte, Size> read_bytes(ZipEntryReader& reader) {
  std::array<std::byte, Size> bytes{};
  std::string error;
  if (!reader.read_exact(bytes.data(), bytes.size(), error)) throw std::runtime_error(error);
  return bytes;
}

// `Bytes` little-endian bytes at `offset`.
template <std::size_t Bytes, std::size_t Size>
std::uint32_t little_endian(const std::array<std::byte, Size>& bytes, std::size_t offset) {
  static_assert(Bytes <= sizeof(std::uint32_t));
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < Bytes; ++index) {
    value |= std::to_integer<std::uint32_t>(bytes[offset + index]) << (8 * index);
  }
  return value;
}

template <std::size_t Size>
bool has_tag(const std::array<std::byte, Size>& bytes, std::size_t offset, std::string_view tag) {
  for (std::size_t index = 0; index < tag.size(); ++index) {
    if (std::to_integer<char>(bytes[offset + index]) != tag[index]) return false;
  }
  return true;
}

std::optional<WavExtent> wav_extent(ZipEntryReader& reader) {
  const auto riff = read_bytes<kRiffHeaderBytes>(reader);
  if (!has_tag(riff, 0, "RIFF") || !has_tag(riff, 8, "WAVE")) return std::nullopt;
  std::optional<std::uint32_t> sample_rate;
  std::uint64_t offset = kRiffHeaderBytes;
  while (true) {
    const auto header = read_bytes<kChunkHeaderBytes>(reader);
    offset += kChunkHeaderBytes;
    const std::uint64_t size = little_endian<4>(header, 4);
    if (has_tag(header, 0, "data")) {
      if (!sample_rate.has_value() || offset + size > reader.size()) return std::nullopt;
      return WavExtent{.sample_rate_hz = *sample_rate,
                       .sample_count = static_cast<std::int64_t>(size / kBytesPerSample)};
    }
    std::uint64_t unread = size + size % 2;
    if (has_tag(header, 0, "fmt ")) {
      if (size < kPcmFormatBytes) return std::nullopt;
      const auto format = read_bytes<kPcmFormatBytes>(reader);
      if (little_endian<2>(format, 0) != kPcmFormatTag ||
          little_endian<2>(format, 2) != kMonoChannels ||
          little_endian<2>(format, 14) != kBitsPerSample) {
        return std::nullopt;
      }
      sample_rate = little_endian<4>(format, 4);
      unread -= kPcmFormatBytes;
    }
    if (offset + size > reader.size()) return std::nullopt;
    std::string error;
    if (!reader.skip(unread, error)) return std::nullopt;
    offset += size + size % 2;
  }
}

}  // namespace

std::optional<WavExtent> packaged_wav_extent(const std::filesystem::path& package_path,
                                             std::string_view entry) {
  try {
    ZipEntryReader reader(package_path, entry);
    return wav_extent(reader);
  } catch (const std::runtime_error&) {
    return std::nullopt;
  }
}

}  // namespace svp::validation::speaker_voice
