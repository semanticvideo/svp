#pragma once

// A face appearance layer (RC2 §13.5, §18.4) for the face tests, built with
// the functions the builder shares, in a video of four shots: two with
// faces, and one so short that no sample falls in it. Every record is kept
// as JSON so a test can damage one part before the layer is written.

#include "embedding_test_package.hpp"
#include "svp/validation/report.hpp"
#include "svp/vision/face_capture/face_capture_parameters.hpp"
#include "svp/vision/face_capture/face_geometry.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace svp::validation::test {

// The size of a video's upright frame and the shape of its pixels.
struct VideoShape {
  std::int32_t width = 1920;
  std::int32_t height = 1080;
  std::int32_t pixel_width = 1;
  std::int32_t pixel_height = 1;
};

struct FaceTestLayer {
  svp::vision::face_capture::FaceCaptureParameters parameters;
  svp::vision::face_capture::FrameSize raster;
  std::vector<nlohmann::json> frames;
  std::vector<nlohmann::json> shots;
  std::vector<nlohmann::json> appearances;
  std::vector<nlohmann::json> detections;
  std::vector<nlohmann::json> snapshots;
  std::vector<nlohmann::json> entities;
  std::vector<nlohmann::json> tracks;
  std::vector<nlohmann::json> processors;
  std::vector<nlohmann::json> model_hashes;
  // provenance/face_capture.json; null writes none.
  nlohmann::json capture;
  // Snapshot files by entry name.
  std::map<std::string, std::string> pictures;
};

// Positions in the appearances of face_layer().
// Runs into the end of its shot.
inline constexpr std::size_t kEndsWithShot = 0;
// One detection.
inline constexpr std::size_t kSingleDetection = 1;
// More detections than snapshots, two of them equally confident.
inline constexpr std::size_t kLongAppearance = 2;
// Starts with kLongAppearance and touches the frame's right and top edges.
inline constexpr std::size_t kAtFrameEdge = 3;
// Crosses from one tracking window into the next.
inline constexpr std::size_t kCrossesWindows = 4;
// Position of the shot without a sample.
inline constexpr std::size_t kShotWithoutSample = 2;

[[nodiscard]] FaceTestLayer completed_face_layer(const VideoShape& shape = {});
// The same faces, with two stretches of samples that did not decode.
[[nodiscard]] FaceTestLayer partial_face_layer();
// A video whose face capture was turned off, and one whose builder has none.
[[nodiscard]] FaceTestLayer disabled_face_layer();
[[nodiscard]] FaceTestLayer absent_face_layer();

// The position of the first record of appearance `number` (from 1).
[[nodiscard]] std::size_t first_record_of(const std::vector<nlohmann::json>& records,
                                          std::size_t number);

// Writes another picture into the layer and makes its record agree.
void set_picture(FaceTestLayer& layer, std::size_t snapshot, const std::string& bytes);

// Writes the layer's records and files over those of a staged package.
void write_face_layer(const std::filesystem::path& staging, const FaceTestLayer& layer);

// The rows a package of the layer needs: the base rows, a keyframe for every
// shot, and a crop of every face entity.
[[nodiscard]] std::vector<FixtureRow> face_layer_rows(const FaceTestLayer& layer);

// The report of a package with the layer, its index, and an embedding for
// everything RC2 §16.2 requires one for.
[[nodiscard]] ValidationReport validate_complete_package(const std::string& name,
                                                         const FaceTestLayer& layer);

// The findings of the three face codes in a package of `layer`, which the
// index and the embeddings do not cover, so a defect reaches the face checks
// whatever else it breaks. `edit` changes the staged files at the end.
[[nodiscard]] std::vector<ValidationFinding> face_findings_of(
    const std::string& name, const FaceTestLayer& layer,
    const std::function<void(const std::filesystem::path& staging)>& edit = {});

// The face findings among all of a report's.
[[nodiscard]] std::vector<ValidationFinding> face_findings(const ValidationReport& report);

// One way to damage a valid layer, and the finding it must give: its code
// and the entry its path names.
struct FaceDamage {
  std::string_view name;
  std::function<void(FaceTestLayer&)> edit;
  std::string_view code;
  std::string_view entry;
};

// Throws for the first damage to `layer` that is not reported so.
void require_reported(const FaceTestLayer& layer, const std::vector<FaceDamage>& damages);

}  // namespace svp::validation::test
