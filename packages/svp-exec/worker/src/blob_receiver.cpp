#include "svp/exec/worker/blob_receiver.hpp"

#include "blake3_stream.hpp"
#include "cas_layout.hpp"
#include "cas_publish.hpp"
#include "svp/exec/worker/worker_error.hpp"
#include "transfer_measure.hpp"

namespace svp::exec::worker {

struct BlobReceiver::Partial {
  explicit Partial(const CasStore& cas)
      : staged{.pending_path = detail::cas_paths(cas.root()).pending / detail::pending_file_name()} {}
  ~Partial() {
    // Never unlink another writer's file if exclusive creation failed.
    if (staged.bytes) detail::discard_staged_blob(staged);
  }
  Partial(const Partial&) = delete;
  Partial& operator=(const Partial&) = delete;

  detail::StagedBlob staged;
  detail::Blake3Stream stream;
};

BlobReceiver::BlobReceiver(CasStore cas) : cas_(std::move(cas)) {}
BlobReceiver::~BlobReceiver() = default;

bool BlobReceiver::has(const BlobRef& blob) const { return cas_.has(blob.blake3); }

void BlobReceiver::put_chunk(const BlobChunk& chunk, std::span<const std::byte> bytes) {
  const BlobRef& blob = chunk.blob;
  auto [it, first] = partial_.try_emplace(blob, cas_);
  auto& part = it->second;
  auto& staged = part.staged;
  if (chunk.offset != staged.bytes || bytes.empty() || bytes.size() > blob.bytes - staged.bytes) {
    throw WorkerError(WorkerErrorCode::protocol,
                      "BLOB_PUT for " + blake3_hex(blob.blake3) + " at offset " +
                          std::to_string(chunk.offset) + " but " + std::to_string(staged.bytes) +
                          " bytes were received so far");
  }
  const bool last = bytes.size() == blob.bytes - staged.bytes;
  {
    const measure::Timer timer(&measure::Times::stream_hash);
    part.stream.update(bytes);
  }
  {
    const measure::Timer timer(&measure::Times::write);
    if (const auto error = detail::append_pending(staged.pending_path, bytes, first, last)) {
      throw WorkerError(WorkerErrorCode::io, "cannot write pending blob: " + error.message());
    }
  }
  staged.bytes += bytes.size();
  if (!last) return;

  // Keep the private pending file alive through verification and publication.
  const auto owner = partial_.extract(it);
  const auto& finished = owner.mapped();
  // The stream replaces the hash taken while copying to the cache. Keep the
  // independent read of the actual synced file, including the length check.
  const auto checked = [&] {
    const measure::Timer timer(&measure::Times::verify);
    return detail::verify_staged(finished.staged, finished.stream.finalize(), blob.blake3);
  }();
  if (checked.status == detail::StageStatus::digest_mismatch) {
    throw WorkerError(WorkerErrorCode::verification,
                      "received blob " + blake3_hex(blob.blake3) + " failed verification");
  }
  if (checked.status != detail::StageStatus::staged) {
    throw WorkerError(WorkerErrorCode::io, "cannot verify pending blob: " + checked.error.message());
  }
  const measure::Timer timer(&measure::Times::store);
  const auto stored = detail::publish(cas_, checked.blob);
  if (!stored) {
    throw WorkerError(WorkerErrorCode::io, "cannot store blob " + blake3_hex(blob.blake3) +
                                               " in the worker cache: " + stored.error().message);
  }
  ++completed_;
}

}  // namespace svp::exec::worker
