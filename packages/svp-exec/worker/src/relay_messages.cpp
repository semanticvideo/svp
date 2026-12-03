#include "svp/exec/worker/relay_messages.hpp"

#include "blob_ref_json.hpp"
#include "hex_bytes.hpp"
#include "message_fields.hpp"
#include "svp/exec/remote/remote_error.hpp"
#include "svp/exec/worker/fleet_crypto.hpp"

#include <limits>
#include <utility>

namespace svp::exec::worker {
namespace {

using namespace detail;

constexpr std::string_view kKindProgress = "progress";
constexpr std::string_view kKindEnd = "end";

nlohmann::json ticket_to_json(const remote::PairingKey& ticket) {
  return nlohmann::json{{"id", ticket.pairing_id}, {"secret", bytes_hex(ticket.secret)}};
}

remote::PairingKey ticket_from_json(const nlohmann::json& body, std::string_view path) {
  const std::string ticket_path = child_path(path, "ticket");
  const nlohmann::json& value = required_object(body, "ticket", path);
  reject_unknown_fields(value, {"id", "secret"}, ticket_path);
  const std::string id = required_string(value, "id", ticket_path);
  const std::optional<std::vector<std::byte>> secret = parse_hex_bytes(
      required_string(value, "secret", ticket_path), remote::kMinPairingSecretBytes);
  if (!secret) {
    throw ExecError(ExecErrorCode::invalid_value,
                    ticket_path + ".secret is not " +
                        std::to_string(remote::kMinPairingSecretBytes) + " bytes of hex");
  }
  remote::PairingKey ticket{.pairing_id = id, .secret = *secret};
  if (!id.starts_with(kRelayTicketIdPrefix)) {
    throw ExecError(ExecErrorCode::invalid_value,
                    ticket_path + ".id is not a relay ticket id: `" + id + "`");
  }
  try {
    remote::validate_pairing_key(ticket);
  } catch (const remote::RemoteTransportError& error) {
    throw ExecError(ExecErrorCode::invalid_value, ticket_path + ": " + error.what());
  }
  return ticket;
}

nlohmann::json endpoint_to_json(const RelayEndpoint& endpoint) {
  return nlohmann::json{{"addresses", endpoint.addresses}, {"port", endpoint.port}};
}

std::vector<std::string> addresses_from_json(const nlohmann::json& body, std::string_view path) {
  std::vector<std::string> addresses;
  const std::string item_path = child_path(path, "addresses");
  for (const nlohmann::json& item : required_array(body, "addresses", path)) {
    if (!item.is_string() || item.get_ref<const std::string&>().empty()) {
      throw ExecError(ExecErrorCode::invalid_value, item_path + " holds a non-string or empty");
    }
    addresses.push_back(item.get<std::string>());
  }
  return addresses;
}

std::uint16_t port_from_json(const nlohmann::json& body, std::string_view path) {
  const std::uint64_t port = required_unsigned(body, "port", path);
  if (port == 0 || port > std::numeric_limits<std::uint16_t>::max()) {
    throw ExecError(ExecErrorCode::invalid_value,
                    child_path(path, "port") + " is not a TCP port: " + std::to_string(port));
  }
  return static_cast<std::uint16_t>(port);
}

RelayEndpoint endpoint_from_json(const nlohmann::json& value, std::string_view path) {
  require_object(value, path);
  reject_unknown_fields(value, {"addresses", "port"}, path);
  return RelayEndpoint{.addresses = addresses_from_json(value, path),
                       .port = port_from_json(value, path)};
}

Frame frame_of(MessageType type, nlohmann::json body) {
  return Frame{.type = type, .body = std::move(body), .payloads = {}};
}

}  // namespace

remote::PairingKey make_relay_ticket() {
  return remote::PairingKey{
      .pairing_id = std::string(kRelayTicketIdPrefix) +
                    bytes_hex(secure_random_bytes(kRelayTicketIdRandomBytes)),
      .secret = secure_random_bytes(remote::kMinPairingSecretBytes)};
}

Frame make_relay_accept_frame(const RelayAccept& accept) {
  return frame_of(MessageType::relay_accept,
                  nlohmann::json{{"blobs", blob_refs_to_json(accept.blobs)},
                                 {"ticket", ticket_to_json(accept.ticket)}});
}

RelayAccept relay_accept_from_frame(const Frame& frame) {
  const std::string path = require_frame(frame, MessageType::relay_accept, 0);
  reject_unknown_fields(frame.body, {"blobs", "ticket"}, path);
  return RelayAccept{.ticket = ticket_from_json(frame.body, path),
                     .blobs = blob_refs_from_json(frame.body, "blobs", path)};
}

Frame make_relay_accept_answer_frame(const RelayAcceptAnswer& answer) {
  if (!answer.accepted) {
    return frame_of(MessageType::relay_accept,
                    nlohmann::json{{"accepted", false}, {"reason", answer.reason}});
  }
  return frame_of(MessageType::relay_accept,
                  nlohmann::json{{"accepted", true},
                                 {"addresses", answer.endpoint.addresses},
                                 {"port", answer.endpoint.port}});
}

RelayAcceptAnswer relay_accept_answer_from_frame(const Frame& frame) {
  const std::string path = require_frame(frame, MessageType::relay_accept, 0);
  RelayAcceptAnswer answer;
  answer.accepted = required_bool(frame.body, "accepted", path);
  if (!answer.accepted) {
    reject_unknown_fields(frame.body, {"accepted", "reason"}, path);
    answer.reason = required_string(frame.body, "reason", path);
    return answer;
  }
  reject_unknown_fields(frame.body, {"accepted", "addresses", "port"}, path);
  answer.endpoint = RelayEndpoint{.addresses = addresses_from_json(frame.body, path),
                                  .port = port_from_json(frame.body, path)};
  return answer;
}

Frame make_relay_forward_frame(const RelayForwardRequest& forward) {
  return frame_of(MessageType::relay_forward,
                  nlohmann::json{{"blobs", blob_refs_to_json(forward.blobs)},
                                 {"ticket", ticket_to_json(forward.ticket)},
                                 {"to", endpoint_to_json(forward.to)}});
}

RelayForwardRequest relay_forward_from_frame(const Frame& frame) {
  const std::string path = require_frame(frame, MessageType::relay_forward, 0);
  reject_unknown_fields(frame.body, {"blobs", "ticket", "to"}, path);
  return RelayForwardRequest{
      .ticket = ticket_from_json(frame.body, path),
      .blobs = blob_refs_from_json(frame.body, "blobs", path),
      .to = endpoint_from_json(required_field(frame.body, "to", path), child_path(path, "to"))};
}

Frame make_relay_forward_answer_frame(const RelayForwardAnswer& answer) {
  nlohmann::json body{{"connected", answer.connected}};
  if (!answer.connected) {
    body["reason"] = answer.reason;
  }
  return frame_of(MessageType::relay_forward, std::move(body));
}

RelayForwardAnswer relay_forward_answer_from_frame(const Frame& frame) {
  const std::string path = require_frame(frame, MessageType::relay_forward, 0);
  RelayForwardAnswer answer;
  answer.connected = required_bool(frame.body, "connected", path);
  if (answer.connected) {
    reject_unknown_fields(frame.body, {"connected"}, path);
  } else {
    reject_unknown_fields(frame.body, {"connected", "reason"}, path);
    answer.reason = required_string(frame.body, "reason", path);
  }
  return answer;
}

Frame make_relay_wait_frame() {
  return frame_of(MessageType::relay_wait, nlohmann::json::object());
}

void relay_wait_from_frame(const Frame& frame) {
  const std::string path = require_frame(frame, MessageType::relay_wait, 0);
  reject_unknown_fields(frame.body, {}, path);
}

Frame make_relay_wait_report_frame(const RelayWaitReport& report) {
  if (!report.ended) {
    return frame_of(MessageType::relay_wait,
                    nlohmann::json{{"kind", std::string(kKindProgress)},
                                   {"received", report.received}});
  }
  return frame_of(MessageType::relay_wait, nlohmann::json{{"complete", report.complete},
                                                          {"kind", std::string(kKindEnd)},
                                                          {"reason", report.reason},
                                                          {"received", report.received}});
}

RelayWaitReport relay_wait_report_from_frame(const Frame& frame) {
  const std::string path = require_frame(frame, MessageType::relay_wait, 0);
  const std::string kind = required_string(frame.body, "kind", path);
  RelayWaitReport report;
  if (kind == kKindProgress) {
    reject_unknown_fields(frame.body, {"kind", "received"}, path);
    report.received = required_unsigned(frame.body, "received", path);
    return report;
  }
  if (kind == kKindEnd) {
    reject_unknown_fields(frame.body, {"complete", "kind", "reason", "received"}, path);
    report.ended = true;
    report.complete = required_bool(frame.body, "complete", path);
    report.reason = required_string(frame.body, "reason", path);
    report.received = required_unsigned(frame.body, "received", path);
    return report;
  }
  throw ExecError(ExecErrorCode::invalid_value,
                  child_path(path, "kind") + " is not a known kind: `" + kind + "`");
}

Frame make_relay_open_frame(const PairingProof& ticket) {
  return frame_of(MessageType::relay_open, nlohmann::json{{"ticket", pairing_proof_to_json(ticket)}});
}

PairingProof relay_open_from_frame(const Frame& frame) {
  const std::string path = require_frame(frame, MessageType::relay_open, 0);
  reject_unknown_fields(frame.body, {"ticket"}, path);
  const std::string ticket_path = child_path(path, "ticket");
  const nlohmann::json& ticket = required_object(frame.body, "ticket", path);
  reject_unknown_fields(ticket, {"id", "proof"}, ticket_path);
  return PairingProof{.pairing_id = required_string(ticket, "id", ticket_path),
                      .proof = required_string(ticket, "proof", ticket_path)};
}

Frame make_relay_open_answer_frame() {
  return frame_of(MessageType::relay_open, nlohmann::json{{"accepted", true}});
}

void relay_open_answer_from_frame(const Frame& frame) {
  const std::string path = require_frame(frame, MessageType::relay_open, 0);
  reject_unknown_fields(frame.body, {"accepted"}, path);
  if (!required_bool(frame.body, "accepted", path)) {
    throw ExecError(ExecErrorCode::invalid_value, child_path(path, "accepted") + " is false");
  }
}

Frame make_relay_done_frame(const RelayDone& done) {
  return frame_of(MessageType::relay_done,
                  nlohmann::json{{"complete", done.complete}, {"reason", done.reason}});
}

RelayDone relay_done_from_frame(const Frame& frame) {
  const std::string path = require_frame(frame, MessageType::relay_done, 0);
  reject_unknown_fields(frame.body, {"complete", "reason"}, path);
  return RelayDone{.complete = required_bool(frame.body, "complete", path),
                   .reason = required_string(frame.body, "reason", path)};
}

}  // namespace svp::exec::worker
