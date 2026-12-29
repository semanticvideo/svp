#pragma once

// The package's primary media item (RC2 §6): the ID the manifest names in
// primary_media_id, and the ref processor records name it by.

#include <string>
#include <string_view>

namespace svp::builder {

inline constexpr std::string_view kPrimaryMediaId = "media_000001";

[[nodiscard]] inline std::string primary_media_ref() {
  return "media/" + std::string{kPrimaryMediaId};
}

}  // namespace svp::builder
