#include "svp/exec/worker/relay_forward.hpp"

#include "svp/exec/exec_error.hpp"
#include "svp/exec/worker/pairing_proof.hpp"
#include "svp/exec/worker/relay_messages.hpp"
#include "svp/exec/worker/worker_error.hpp"

#include <algorithm>
#include <utility>

namespace svp::exec::worker {
namespace {

// The other worker's ERROR, or its frame of `expected` type.
Frame expect_answer(StallGuard& stall, FrameReader& reader, MessageType expected) {
  std::optional<Frame> frame = stall.read(reader);
  if (!frame) {
    throw WorkerError(WorkerErrorCode::refused, "the next worker closed the relay connection");
  }
  if (frame->type == MessageType::error) {
    const std::string message = frame->body.is_object() && frame->body.contains("message") &&
                                        frame->body["message"].is_string()
                                    ? frame->body["message"].get<std::string>()
                                    : std::string("no reason given");
    throw WorkerError(WorkerErrorCode::refused, "the next worker refused the relay: " + message);
  }
  if (frame->type != expected) {
    throw WorkerError(WorkerErrorCode::protocol,
                      "the next worker answered " + std::string(message_type_name(frame->type)) +
                          ", not " + std::string(message_type_name(expected)));
  }
  return std::move(*frame);
}

}  // namespace

RelayForward::RelayForward(RelayLink link, const remote::PairingKey& ticket,
                           std::vector<BlobRef> blobs, std::chrono::milliseconds stall_limit)
    : link_(std::move(link)),
      blobs_(std::move(blobs)),
      stall_(stall_limit, [this] { close(); }, "the next worker") {
  try {
    stall_.write(*link_.writer, make_relay_open_frame(make_pairing_proof(ticket, link_.exporter)));
    relay_open_answer_from_frame(expect_answer(stall_, *link_.reader, MessageType::relay_open));
  } catch (...) {
    close();
    throw;
  }
}

RelayForward::~RelayForward() { close(); }

void RelayForward::fail(std::string why) {
  {
    const std::lock_guard lock(mutex_);
    if (failure_.empty()) {
      failure_ = std::move(why);
    }
  }
  close();
}

std::string RelayForward::failure() const {
  const std::lock_guard lock(mutex_);
  return failure_;
}

void RelayForward::close() {
  if (link_.cancel) {
    link_.cancel();
  }
}

bool RelayForward::carries(const BlobRef& blob) const {
  return std::find(blobs_.begin(), blobs_.end(), blob) != blobs_.end();
}

bool RelayForward::still_to_pass(const BlobRef& blob) const {
  const auto found = std::find(blobs_.begin(), blobs_.end(), blob);
  return found != blobs_.end() &&
         static_cast<std::size_t>(found - blobs_.begin()) >= next_blob_;
}

bool RelayForward::all_passed() const { return next_blob_ == blobs_.size(); }

void RelayForward::pass(const BlobChunk& chunk, std::span<const std::byte> bytes) {
  if (!carries(chunk.blob) || !failure().empty()) {
    return;
  }
  if (all_passed() || chunk.blob != blobs_[next_blob_] || chunk.offset != next_offset_) {
    fail("a chunk of blob " + blake3_hex(chunk.blob.blake3) + " arrived out of order");
    return;
  }
  try {
    stall_.write(*link_.writer,
                 make_blob_chunk_frame(chunk, std::vector<std::byte>(bytes.begin(), bytes.end())));
  } catch (const std::exception& error) {
    fail(std::string("passing a chunk on failed: ") + error.what());
    return;
  }
  next_offset_ += bytes.size();
  if (next_offset_ == chunk.blob.bytes) {
    ++next_blob_;
    next_offset_ = 0;
  }
}

std::string RelayForward::finish() {
  if (finished_) {
    return finish_result_;
  }
  finished_ = true;
  if (std::string failed = failure(); !failed.empty()) {
    finish_result_ = std::move(failed);
  } else if (!all_passed()) {
    finish_result_ = "the forward ended before every blob was passed on";
  } else {
    try {
      const RelayDone done =
          relay_done_from_frame(expect_answer(stall_, *link_.reader, MessageType::relay_done));
      if (!done.complete) {
        finish_result_ = "the next worker did not store the blobs: " + done.reason;
      }
    } catch (const std::exception& error) {
      finish_result_ = std::string("the next worker did not confirm the blobs: ") + error.what();
    }
  }
  close();
  return finish_result_;
}

}  // namespace svp::exec::worker
