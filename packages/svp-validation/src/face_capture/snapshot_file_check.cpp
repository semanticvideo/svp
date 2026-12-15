#include "face_capture/snapshot_file_check.hpp"

#include "blake3_digest.hpp"
#include "digest_hex.hpp"
#include "face_capture/absent_layer_check.hpp"
#include "face_capture/snapshot_jpeg.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"
#include "zip_entry_reader.hpp"

#include <cstddef>
#include <exception>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;

void finding(const FaceCheck& check, const SnapshotRecord& snapshot, std::string cause) {
  check.record(kCodeFaceSnapshotPayload, policy::kFaceSnapshotsEntry, snapshot.line,
               std::move(cause), snapshot.id);
}

// Every path a snapshot record names, fit for its schema or not.
std::unordered_set<std::string> named_paths(const FaceCheck& check) {
  std::unordered_set<std::string> paths;
  for (const auto& record : check.layers.layer(policy::kFaceSnapshotsEntry, "id").records) {
    if (auto path = json_string_field(record.value, "path")) paths.insert(std::move(*path));
  }
  return paths;
}

void check_file(const FaceCheck& check, const SnapshotRecord& snapshot,
                const std::shared_ptr<zip_t>& archive) {
  if (std::cmp_greater(snapshot.bytes, policy::kMaxSnapshotBytes)) {
    finding(check, snapshot, "snapshot record gives more bytes than the policy's "
                             "max_snapshot_bytes");
    return;
  }
  ZipEntryReader file(archive, snapshot.path);
  const std::uint64_t size = file.size();
  if (size > policy::kMaxSnapshotBytes) {
    finding(check, snapshot, "snapshot file is larger than the policy's max_snapshot_bytes");
    return;
  }
  if (std::cmp_not_equal(snapshot.bytes, size)) {
    finding(check, snapshot, "snapshot file does not have the recorded number of bytes");
    return;
  }
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  std::string error;
  if (!file.read_exact(bytes.data(), bytes.size(), error)) {
    finding(check, snapshot, "snapshot file cannot be read");
    return;
  }
  if (digest_hex(blake3_of(bytes)) != snapshot.blake3) {
    finding(check, snapshot, "snapshot file does not have the recorded digest");
  }
  if (const auto defect = snapshot_jpeg_defect(bytes)) {
    finding(check, snapshot, "snapshot file " + std::string{*defect});
  }
}

}  // namespace

void check_snapshot_files(const FaceCheck& check, std::span<const AppearanceRecord> appearances) {
  const auto files = snapshot_files(check.layout);
  const auto named = named_paths(check);
  for (const auto& file : files) {
    if (!named.contains(file)) {
      check.whole_entry(kCodeFaceSnapshotPayload, file, "snapshot file has no snapshot record",
                        file);
    }
  }

  std::shared_ptr<zip_t> archive;
  std::unordered_set<std::string> read;
  for (const AppearanceRecord& appearance : appearances) {
    for (const SnapshotRecord& snapshot : appearance.snapshots) {
      if (!check.layers.has_entry(snapshot.path)) {
        finding(check, snapshot, "snapshot file is missing");
        continue;
      }
      if (!read.insert(snapshot.path).second) {
        finding(check, snapshot, "snapshot file belongs to more than one snapshot record");
        continue;
      }
      try {
        if (archive == nullptr) archive = open_zip_archive(check.layers.package_path());
        check_file(check, snapshot, archive);
      } catch (const std::exception&) {
        finding(check, snapshot, "snapshot file cannot be read");
      }
    }
  }
}

}  // namespace svp::validation::face_capture
