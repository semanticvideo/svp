#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// nomic_vision_v1_5_crop_fit_v1 (RC2 §5.10 item 2): the model input of an
// entity primary crop. Its contract values live here: the preprocessing ID
// and the fill, both declared by spec/registries/reference-model-set.json;
// the input side is the vision model's (vision_embedding_input.hpp).

#include "svp/vision/entity_crop_job.hpp"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace svp::vision {

inline constexpr std::string_view kEntityCropPreprocessingId = "nomic_vision_v1_5_crop_fit_v1";
// The CLIP channel mean rounded to 8-bit sRGB, so filled pixels normalize to
// about zero.
inline constexpr std::array<std::uint8_t, 3> kEntityCropFillRgb{123, 117, 104};

// Bilinear resize so the longer side is the model input side with the aspect
// ratio kept, centered at the floor offset on a canvas of kEntityCropFillRgb,
// then CLIP-normalized CHW.
[[nodiscard]] std::vector<float> entity_crop_fit_model_input(const EntityCropPixels& crop);

}  // namespace svp::vision
