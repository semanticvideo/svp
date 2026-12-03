#include "svp/exec/worker/relay_link.hpp"

#include "svp/exec/remote/remote_connector.hpp"
#include "svp/exec/remote/remote_error.hpp"
#include "svp/exec/worker/pairing_proof.hpp"
#include "svp/exec/worker/worker_error.hpp"

#include <utility>

namespace svp::exec::worker {
namespace {

// The stream and its framing, destroyed framing first.
struct RelayTransport {
  std::unique_ptr<remote::RemoteStream> stream;
  std::unique_ptr<StreamFrameReader> reader;
  std::unique_ptr<StreamFrameWriter> writer;

  ~RelayTransport() {
    writer.reset();
    reader.reset();
    if (stream) {
      stream->cancel();
    }
  }
};

// Reads and writes through the transport the link keeps alive.
class TransportReader final : public FrameReader {
 public:
  explicit TransportReader(std::shared_ptr<RelayTransport> transport)
      : transport_(std::move(transport)) {}
  [[nodiscard]] std::optional<Frame> read() override { return transport_->reader->read(); }

 private:
  std::shared_ptr<RelayTransport> transport_;
};

class TransportWriter final : public FrameWriter {
 public:
  explicit TransportWriter(std::shared_ptr<RelayTransport> transport)
      : transport_(std::move(transport)) {}
  void write(const Frame& frame) override { transport_->writer->write(frame); }

 private:
  std::shared_ptr<RelayTransport> transport_;
};

}  // namespace

RelayLink dial_relay(const RelayEndpoint& to, const remote::PairingKey& ticket,
                     const FrameLimits& limits) {
  remote::RemoteConnector connector(remote::RemoteConnectorOptions{
      .pairing = ticket,
      .worker_id = {},
      .routes = {},
      .transport = {},
      .addresses = {},
      .endpoints = remote::KnownEndpoints{.addresses = to.addresses, .port = to.port}});
  remote::RemoteConnection connection = connector.connect();
  const std::optional<std::vector<std::byte>> exporter =
      connection.stream->export_keying_material(kPairingProofExporterLabel,
                                                kPairingProofExporterBytes);
  if (!exporter) {
    connection.stream->cancel();
    throw WorkerError(WorkerErrorCode::protocol,
                      "the relay connection offers no TLS exporter to prove the ticket with");
  }
  auto transport = std::make_shared<RelayTransport>();
  transport->stream = std::move(connection.stream);
  transport->reader = std::make_unique<StreamFrameReader>(*transport->stream, limits);
  transport->writer = std::make_unique<StreamFrameWriter>(*transport->stream, limits);
  remote::RemoteStream* const stream = transport->stream.get();
  RelayLink link;
  link.reader = std::make_unique<TransportReader>(transport);
  link.writer = std::make_unique<TransportWriter>(transport);
  link.cancel = [stream] { stream->cancel(); };
  link.exporter = *exporter;
  link.transport = transport;
  return link;
}

}  // namespace svp::exec::worker
