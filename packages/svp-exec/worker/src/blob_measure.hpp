#pragma once

#include "transfer_measure.hpp"
#include "svp/exec/worker/transfer_messages.hpp"

#include "svp/progress/measurement_log.hpp"

namespace svp::exec::worker {

// Receive and send durations overlap. Report
// one record per verified blob, keyed by content, never by a local path.
struct BlobMeasure {
  measure::Times totals;
  double start{}, chunk_start{}, last_read{}, first_forward{}, forward{};
  std::uint64_t chunks{}, forwarded{};

  void received(const measure::FrameScope& frame) {
    if (!chunks++) start = frame.start;
    chunk_start = frame.start;
    last_read = frame.read_end;
  }

  void record(const BlobChunk& chunk, std::size_t size, bool relay) {
    const auto& t = *measure::active;
    totals.stream_hash += t.stream_hash;
    totals.write += t.write;
    totals.verify += t.verify;
    totals.store += t.store;
    totals.receive += t.receive;
    totals.send += t.send;
    totals.decode_hash += t.decode_hash;
    totals.encode_hash += t.encode_hash;
    totals.cache_read += t.cache_read;
    totals.cache_hash += t.cache_hash;
    totals.cache_write += t.cache_write;
    if (progress::measurement_enabled()) {
      try {
        progress::measurement_log("transfer_chunk", nlohmann::json{
            {"relay", relay}, {"offset", chunk.offset}, {"bytes", size},
            {"total", chunk.blob.bytes}, {"blob", blake3_hex(chunk.blob.blake3)},
            {"start", chunk_start}, {"read_end", last_read}, {"end", measure::epoch()}}.dump());
      } catch (...) { /* No change to the transfer on a logging error. */ }
    }
    if (chunk.offset + size != chunk.blob.bytes) return;
    const nlohmann::json row{
        {"digest", blake3_hex(chunk.blob.blake3)}, {"bytes", chunk.blob.bytes},
        {"relay", relay}, {"chunks", chunks}, {"forwarded", forwarded},
        {"start", start}, {"last_read", last_read}, {"first_forward", first_forward},
        {"verified", measure::epoch()}, {"receive_s", totals.receive},
        {"chunk_hash_s", totals.decode_hash}, {"forward_s", forward},
        {"forward_stream_s", totals.send}, {"forward_hash_s", totals.encode_hash},
        {"stream_hash_s", totals.stream_hash}, {"write_s", totals.write},
        {"file_verify_s", totals.verify}, {"cache_s", totals.store},
        {"cache_read_s", totals.cache_read}, {"cache_hash_s", totals.cache_hash},
        {"cache_write_s", totals.cache_write}};
    svp::progress::measurement_log("source_hop", row.dump());
    *this = {};
  }
};

}  // namespace svp::exec::worker
