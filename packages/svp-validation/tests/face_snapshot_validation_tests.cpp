// Face snapshots (RC2 §13.5.2 Snapshots, §23 rule 23): which detections have
// a picture, what its record says, and the file it names.

#include "face_test_layer.hpp"
#include "face_test_picture.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace policy = svp::vision::face_capture;
using namespace svp::validation::test;
using nlohmann::json;
using svp::validation::kCodeFaceSnapshotPayload;

constexpr std::string_view kUnrecordedSnapshot = "entities/face_snapshots/facesnap_000077_1.jpg";

std::size_t first_snapshot(const FaceTestLayer& layer, std::size_t position) {
  return first_record_of(layer.snapshots, position + 1);
}

FaceDamage snapshot_damage(std::string_view name, std::function<void(FaceTestLayer&)> edit) {
  return {name, std::move(edit), kCodeFaceSnapshotPayload, policy::kFaceSnapshotsEntry};
}

// Sets one field of the long appearance's second snapshot.
FaceDamage snapshot_field(std::string_view name, const char* field, json value) {
  return snapshot_damage(name, [=](FaceTestLayer& layer) {
    layer.snapshots[first_snapshot(layer, kLongAppearance) + 1][field] = value;
  });
}

// Replaces the first picture, with a record that agrees with it.
FaceDamage picture(std::string_view name, std::string bytes) {
  return snapshot_damage(name, [bytes = std::move(bytes)](FaceTestLayer& layer) {
    set_picture(layer, 0, bytes);
  });
}

std::string path_of(const FaceTestLayer& layer, std::size_t snapshot) {
  return layer.snapshots[snapshot].at("path");
}

void test_records() {
  require_reported(
      completed_face_layer(),
      {
          snapshot_field("a snapshot ID out of order", "id", policy::face_snapshot_id(3, 3)),
          snapshot_field("an unknown appearance", "appearance_id",
                         policy::face_appearance_id(99)),
          snapshot_field("a wrong rank", "rank", 1),
          snapshot_field("the largest rank", "rank", std::numeric_limits<std::uint64_t>::max()),
          snapshot_field("another picture's path", "path", policy::face_snapshot_entry(1, 1)),
          snapshot_field("a path outside the folder", "path", "../snapshot.jpg"),
          snapshot_field("another media type", "media_type", "image/png"),
          snapshot_field("another width", "width", policy::kSnapshotEdgePx / 2),
          snapshot_field("a detection of another appearance", "detection_id",
                         policy::face_detection_id(1, 1)),
          snapshot_field("a digest of another file", "blake3", std::string(64, '0')),
          snapshot_field("another file size", "bytes", 1),
          snapshot_field("landmarks for another model", "landmarks_px", {{1, 2}, {3, 4}}),
          snapshot_damage("two ranks exchanged",
                          [](FaceTestLayer& layer) {
                            auto& first = layer.snapshots[first_snapshot(layer, kLongAppearance)];
                            auto& second =
                                layer.snapshots[first_snapshot(layer, kLongAppearance) + 1];
                            std::swap(first["detection_id"], second["detection_id"]);
                            std::swap(first["crop_box_norm"], second["crop_box_norm"]);
                          }),
          snapshot_damage("a square beside its detection",
                          [](FaceTestLayer& layer) {
                            const double pixel = 1.0 / layer.parameters.face_frame.width;
                            auto& square = layer.snapshots[0]["crop_box_norm"];
                            for (const std::size_t edge : {0, 2}) {
                              square[edge] = square[edge].get<double>() + 2 * pixel;
                            }
                          }),
          snapshot_damage("a square that is none",
                          [](FaceTestLayer& layer) {
                            const double pixel = 1.0 / layer.parameters.face_frame.height;
                            auto& square = layer.snapshots[0]["crop_box_norm"];
                            square[3] = square[3].get<double>() + pixel;
                          }),
          snapshot_field("a square beyond every frame", "crop_box_norm",
                         {-1e308, -1e308, 1e308, 1e308}),
      });
}

// The three most confident detections have the pictures, and the earlier of
// two that are equal comes first.
void test_selection() {
  const auto layer = completed_face_layer();
  require_reported(
      layer,
      {
          snapshot_damage("a less confident detection",
                          [](FaceTestLayer& damaged) {
                            const auto best = first_record_of(damaged.detections, 3) + 4;
                            damaged.detections[best]["confidence"] = policy::kMinConfidence;
                          }),
          {"a missing snapshot",
           [](FaceTestLayer& damaged) {
             const auto last = first_snapshot(damaged, kLongAppearance) + 2;
             damaged.pictures.erase(path_of(damaged, last));
             damaged.snapshots.erase(damaged.snapshots.begin() +
                                     static_cast<std::ptrdiff_t>(last));
           },
           kCodeFaceSnapshotPayload, policy::kFaceAppearancesEntry},
          {"a fourth snapshot",
           [](FaceTestLayer& damaged) {
             const auto last = first_snapshot(damaged, kLongAppearance) + 2;
             json fourth = damaged.snapshots[last];
             fourth["id"] = policy::face_snapshot_id(3, 4);
             fourth["rank"] = 4;
             fourth["path"] = policy::face_snapshot_entry(3, 4);
             damaged.snapshots.insert(
                 damaged.snapshots.begin() + static_cast<std::ptrdiff_t>(last) + 1, fourth);
             set_picture(damaged, last + 1, test_picture(99));
           },
           kCodeFaceSnapshotPayload, policy::kFaceAppearancesEntry},
      });
}

void test_files() {
  const auto layer = completed_face_layer();
  // As many coded bytes as the policy allows in a whole file, and one more.
  const std::string frame_of_file = jpeg_of(picture_segments(), "");
  const auto picture_of_size = [&](std::size_t size) {
    return jpeg_of(picture_segments(), std::string(size - frame_of_file.size(), 'x'));
  };
  auto with_exif = picture_segments();
  with_exif.insert(with_exif.begin(), {0xE1, std::string("Exif\0\0MM", 8)});

  require_reported(
      layer,
      {
          snapshot_damage("a missing file",
                          [](FaceTestLayer& damaged) {
                            damaged.pictures.erase(path_of(damaged, 0));
                          }),
          snapshot_damage("a file that changed and kept its size",
                          [](FaceTestLayer& damaged) {
                            damaged.pictures[path_of(damaged, 0)] = test_picture(2);
                          }),
          snapshot_damage("a file cut short",
                          [](FaceTestLayer& damaged) {
                            damaged.pictures[path_of(damaged, 0)].pop_back();
                          }),
          snapshot_damage("an oversized file behind a small recorded size",
                          [&](FaceTestLayer& damaged) {
                            damaged.pictures[path_of(damaged, 0)] =
                                picture_of_size(policy::kMaxSnapshotBytes + 1);
                          }),
          picture("a file above the policy's size", picture_of_size(policy::kMaxSnapshotBytes + 1)),
          picture("a picture cut short and recorded so", test_picture(1).substr(0, 100)),
          picture("a picture with EXIF", jpeg_of(with_exif, picture_scan(1))),
          picture("a file that is no picture", "not a picture"),
          picture("a second picture in one file", test_picture(1) + test_picture(2)),
          {"a file without a record",
           [](FaceTestLayer& damaged) {
             damaged.pictures[std::string(kUnrecordedSnapshot)] = test_picture(77);
           },
           kCodeFaceSnapshotPayload, kUnrecordedSnapshot},
          {"another file in the folder",
           [](FaceTestLayer& damaged) {
             damaged.pictures[std::string(policy::kFaceSnapshotFolder) + "vectors.bin"] = "x";
           },
           kCodeFaceSnapshotPayload, policy::kFaceSnapshotFolder},
      });

  FaceTestLayer largest = layer;
  set_picture(largest, 0, picture_of_size(policy::kMaxSnapshotBytes));
  require(face_findings_of("largest-picture", largest).empty(),
          "a file of exactly the policy's size is accepted");
}

// A damaged file reports each defect once for all its records.
void test_findings_are_grouped() {
  FaceTestLayer layer = completed_face_layer();
  for (std::size_t snapshot = 0; snapshot < layer.snapshots.size(); ++snapshot) {
    set_picture(layer, snapshot, "x" + std::to_string(snapshot));
  }
  require(face_findings_of("grouped", layer).size() == 1,
          "one defect of every picture is one finding");
}

}  // namespace

int main() {
  try {
    test_records();
    test_selection();
    test_files();
    test_findings_are_grouped();
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
  std::cout << "face snapshot validation tests passed\n";
  return 0;
}
