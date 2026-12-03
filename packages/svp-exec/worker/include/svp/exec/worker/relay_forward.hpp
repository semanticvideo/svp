#pragma once

// The sending side of one hop of a source relay (relay_messages.hpp): passes
// a ticket's blobs on to the next worker as they arrive on this one, chunk by
// chunk and in order, before this worker stores its own copy, so every
// worker of a chain receives at once. A forward that fails never fails the
// session receiving here: it passes nothing more, and the worker after it
// is sent its copy another way.

#include "svp/exec/remote/pairing_key.hpp"
#include "svp/exec/worker/relay_link.hpp"
#include "svp/exec/worker/transfer_messages.hpp"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace svp::exec::worker {

class RelayForward {
 public:
  // Sends RELAY_OPEN with the ticket's proof over `link` and waits for the
  // other worker to take the connection. Throws WorkerError(refused) when it
  // does not, ExecError when the link fails.
  RelayForward(RelayLink link, const svp::exec::remote::PairingKey& ticket,
               std::vector<BlobRef> blobs);
  // Closes the link.
  ~RelayForward();
  RelayForward(const RelayForward&) = delete;
  RelayForward& operator=(const RelayForward&) = delete;

  // Passes one chunk received here on, when it is the next chunk of the
  // ticket's blobs; a chunk of any other blob is not the forward's and is
  // ignored. Never throws: a ticket chunk out of order, or one the link
  // fails to write, fails the forward, which then passes nothing more.
  void pass(const BlobChunk& chunk, std::span<const std::byte> bytes);

  // `blob` is one of the blobs this forward passes on.
  [[nodiscard]] bool carries(const BlobRef& blob) const;

  // Every chunk of every blob was passed on.
  [[nodiscard]] bool all_passed() const;

  // Once all_passed(): waits for the other worker's RELAY_DONE and returns
  // "" when it stored every blob, else why not. Called before then, or
  // after a failure, it says why the forward did not finish. Either way the
  // link is closed afterwards. Never throws; the first call decides.
  std::string finish();

  // Cancels the link, so a pass() or finish() blocked on it returns.
  // Thread-safe.
  void close();

  // Why the forward failed; "" while it has not.
  [[nodiscard]] std::string failure() const;

 private:
  void fail(std::string why);

  RelayLink link_;
  std::vector<BlobRef> blobs_;
  // The blob and offset the next chunk passed must have.
  std::size_t next_blob_ = 0;
  std::uint64_t next_offset_ = 0;
  mutable std::mutex mutex_;
  std::string failure_;
  bool finished_ = false;
  std::string finish_result_;
};

}  // namespace svp::exec::worker
