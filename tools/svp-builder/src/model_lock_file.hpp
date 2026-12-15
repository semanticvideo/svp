#pragma once

// The file name of a model cache's root model lock, which pins every bundle
// the cache holds.

#include <string_view>

namespace svp::builder {

inline constexpr std::string_view kModelLockFileName = "model-lock.json";

}  // namespace svp::builder
