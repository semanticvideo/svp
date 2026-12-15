#pragma once

#include <string_view>

namespace svp::vision {

// The reference model set's vision embedding contract the shot keyframe path
// implements (RC2 §5.10, spec/registries/reference-model-set.json): the whole
// frame stretched to the 224x224 input, CLIP channel normalization, class
// token, L2 normalization.
inline constexpr std::string_view kShotKeyframePreprocessingId =
    "nomic_vision_v1_5_frame_stretch_v1";

}  // namespace svp::vision
