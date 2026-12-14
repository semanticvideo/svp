#pragma once

#include "blob_measure.hpp"
#include "svp/exec/worker/blob_receiver.hpp"
#include "svp/exec/worker/relay_forward.hpp"

#include <future>
#include <memory>

namespace svp::exec::worker {

// One in-flight send per connection. This is the smallest window that allows
// full duplex: one immutable BLOB_PUT shared by disk and sender, and one
// incoming frame bounded by FrameLimits. The normal encoder owns its wire
// buffer. No queue grows with file size or the speed difference between peers.
class ChunkForward {
 public:
  ~ChunkForward() {
    if (pending_.valid()) {
      // The input ended or local storage failed. Wake a blocked writer before
      // the future joins it. No sender can outlive the link or the session.
      link_->close();
      pending_.wait();
    }
  }

  // Called after reading the next frame, before handling ANY of its messages
  // (including shutdown, presence queries and changes to the forward).
  void drain() {
    if (!pending_.valid()) return;
    const auto sent = pending_.get();
    if (timing_) {
      timing_->forward += sent.elapsed;
      timing_->totals.send += sent.stream;
      timing_->totals.encode_hash += sent.hash;
    }
    link_.reset();
  }

  void receive(const std::shared_ptr<RelayForward>& link, BlobReceiver& receiver,
               BlobMeasure* timing, const BlobChunk& chunk, FramePayload& bytes, bool relay) {
    drain();
    const auto size = bytes.size();
    if (link && link->carries(chunk.blob) && link->failure().empty()) {
      auto frame = std::make_shared<const Frame>(make_blob_chunk_frame(chunk, std::move(bytes)));
      link_ = link;
      timing_ = timing;
      if (timing && !timing->forwarded++) timing->first_forward = measure::epoch();
      // Allow synchronous fallback when a sender thread cannot be started.
      pending_ = std::async(std::launch::async | std::launch::deferred,
                            [link, chunk, frame, enabled = timing != nullptr] {
        if (!enabled) {
          link->pass(chunk, *frame);
          return Sent{};
        }
        measure::FrameScope scope(true);
        const auto start = measure::Clock::now();
        link->pass(chunk, *frame);
        return Sent{std::chrono::duration<double>(measure::Clock::now() - start).count(),
                    scope.times.send, scope.times.encode_hash};
      });
      receiver.put_chunk(chunk, frame->payloads.front());
    } else {
      receiver.put_chunk(chunk, bytes);
    }
    // Last chunk is a barrier. Do not acknowledge, finish the link or release
    // the per-blob timing record until both operations have completed.
    if (chunk.offset + size == chunk.blob.bytes) drain();
    if (timing) timing->record(chunk, size, relay);
  }

 private:
  struct Sent {
    double elapsed, stream, hash;
  };
  std::shared_ptr<RelayForward> link_;
  BlobMeasure* timing_ = nullptr;
  std::future<Sent> pending_;
};

}  // namespace svp::exec::worker
