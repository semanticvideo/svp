#pragma once

#include <mutex>

namespace svp::vision::visual_entity_internal {

// Quiet batches may overlap. The first saves stderr and the last restores it.
// Other process-wide redirectors still exclude both descriptor transitions.
class OutlineSilence {
 public:
  OutlineSilence();
  ~OutlineSilence();
  OutlineSilence(const OutlineSilence&) = delete;
  OutlineSilence& operator=(const OutlineSilence&) = delete;

 private:
  bool joined_ = false;
};

// Hold while writing measurements that must survive any active redirect.
std::unique_lock<std::recursive_mutex> lock_visible_stderr();

}  // namespace svp::vision::visual_entity_internal
