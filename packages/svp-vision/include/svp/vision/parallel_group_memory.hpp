#pragma once

// The memory check every local parallel batch of svp-vision makes before it
// starts another group (evidence crops, entity crops): the one owner of the
// limit and of what an unreadable pressure level means.

namespace svp::vision {

// False once the kernel reports memory pressure above normal and so begins
// reclaiming memory. True when the level cannot be read: the check only
// holds back extra groups and never the first one.
[[nodiscard]] bool memory_allows_parallel_group();

}  // namespace svp::vision
