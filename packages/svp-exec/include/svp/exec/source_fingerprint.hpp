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
// Throws JournalError(io_error) when the file cannot be read. When set,
// `on_hashed` is called after each run of bytes. Exceptions from the
// observer end the hash and reach the caller.
[[nodiscard]] SourceFingerprintRecord fingerprint_source(std::string source_id,
                                                         const std::filesystem::path& path,
                                                         const SourceHashedBytes& on_hashed = {});

}  // namespace svp::exec
