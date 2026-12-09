#pragma once

#include "svp/exec/journal_records.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace svp::exec {

// Called on the hashing thread with the size of each run of bytes just
// hashed; the sizes add up to the file's size by the time the hash ends.
using SourceHashedBytes = std::function<void(std::uint64_t bytes)>;

// Streams `path` through BLAKE3 and records its size and modification time.
// Throws JournalError(io_error) when the file cannot be read.
[[nodiscard]] SourceFingerprintRecord fingerprint_source(std::string source_id,
                                                         const std::filesystem::path& path);

// As above, telling `on_hashed` (when set) each run of bytes as it is
// hashed, so a caller can report how far a long hash has come. What
// `on_hashed` throws ends the hash and reaches the caller.
[[nodiscard]] SourceFingerprintRecord fingerprint_source(std::string source_id,
                                                         const std::filesystem::path& path,
                                                         const SourceHashedBytes& on_hashed);

}  // namespace svp::exec
