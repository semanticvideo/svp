// Owned by Wave 2 area C (entity primary crops): canonical entity primary crop inputs (RC2 §16.2.7).
#include "svp/vision/entity_crop_input.hpp"

#include "svp/vision/vision_embedding_input.hpp"

#include <opencv2/imgproc.hpp>

#include <algorithm>

namespace svp::vision {

std::vector<float> entity_crop_fit_model_input(const EntityCropPixels& crop) {
  constexpr int kSide = kVisionEmbeddingInputSide;
  const int longer = std::max(crop.width, crop.height);
  const int shorter = std::min(crop.width, crop.height);
  // RC2 §5.10 item 2: max(1, floor((short × side + floor(long / 2)) / long)).
  const int fitted_shorter = std::max(1, (shorter * kSide + longer / 2) / longer);
  const int width = crop.width >= crop.height ? kSide : fitted_shorter;
  const int height = crop.width >= crop.height ? fitted_shorter : kSide;

  const ColorRasterFrame frame{"", 0, crop.width, crop.height, true, crop.pixels};
  cv::Mat resized;
  cv::resize(srgb8_frame_to_cv_mat(frame), resized, cv::Size(width, height), 0.0, 0.0,
             cv::INTER_LINEAR);
  cv::Mat canvas(kSide, kSide, CV_8UC3,
                 cv::Scalar(kEntityCropFillRgb[0], kEntityCropFillRgb[1], kEntityCropFillRgb[2]));
  resized.copyTo(canvas(cv::Rect((kSide - width) / 2, (kSide - height) / 2, width, height)));
  return frame_to_clip_normalized_chw(canvas);
}

}  // namespace svp::vision
