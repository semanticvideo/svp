#pragma once

#include "svp/exec/cas_store.hpp"
#include "verified_blob.hpp"

namespace svp::exec::detail {

// Only for successful stage results from this store's pending directory.
// Reuse an intact copy or publish read-only, atomically, with directory sync.
CacheResult<Blake3Digest> publish(CasStore& store, const StagedBlob& staged);

}  // namespace svp::exec::detail
