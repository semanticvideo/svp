#include "svp/exec/worker/advertised_records.hpp"

#include "svp/exec/remote/transport_policy.hpp"
#include "svp/exec/worker/fleet_join.hpp"
#include "svp/exec/worker/worker_error.hpp"
#include "svp/exec/worker/worker_identity.hpp"

#include <optional>

namespace svp::exec::worker {

namespace remote = svp::exec::remote;

remote::ServiceAdvertisement worker_advertisement(std::string_view name,
                                                  std::string_view worker_id,
                                                  std::uint16_t port) {
  return remote::ServiceAdvertisement{
      .name = std::string(name),
      .port = port,
      .txt = {{std::string(remote::kWorkerTxtKey), std::string(worker_id)}}};
}

remote::ServiceAdvertisement pairing_advertisement(std::string_view pairing_id,
                                                   std::string_view worker_id,
                                                   std::uint16_t port) {
  return remote::ServiceAdvertisement{
      .name = std::string(pairing_id),
      .port = port,
      .txt = {{std::string(remote::kPairingTxtKey), std::string(pairing_id)},
              {std::string(remote::kWorkerTxtKey), std::string(worker_id)}}};
}

remote::ServiceAdvertisement join_advertisement(const WorkerJoinCredential& credential,
                                                std::string_view worker_id,
                                                std::uint16_t port) {
  return remote::ServiceAdvertisement{
      .name = credential.worker_join_id,
      .port = port,
      .txt = {{std::string(remote::kPairingTxtKey), credential.worker_join_id},
              {std::string(kFleetTxtKey), credential.token.fleet_id},
              {std::string(kJoinTxtKey), join_txt_value(credential)},
              {std::string(remote::kWorkerTxtKey), std::string(worker_id)}}};
}

std::vector<remote::ServiceAdvertisement> current_advertisements(const WorkerLayout& layout,
                                                                std::uint16_t session_port,
                                                                std::uint16_t join_port) {
  const std::optional<std::string> worker_id = load_worker_id(layout);
  if (!worker_id) {
    throw WorkerError(WorkerErrorCode::configuration,
                      "no worker id under " + layout.root.string() +
                          "; the worker agent has not run there yet");
  }
  std::vector<remote::ServiceAdvertisement> records;
  records.push_back(worker_advertisement({}, *worker_id, session_port));
  if (std::optional<WorkerJoinCredential> credential = load_worker_join_credential(layout)) {
    // The agent saves the migrated credential when it starts.
    if (migrate_join_credential(*credential)) {
      throw WorkerError(WorkerErrorCode::configuration,
                        "the join credential under " + layout.root.string() +
                            " predates worker keys; the worker agent migrates it when it starts");
    }
    records.push_back(join_advertisement(*credential, *worker_id, join_port));
  }
  return records;
}

std::string advertisement_line(std::string_view address,
                               const remote::ServiceAdvertisement& record) {
  std::string line = std::string(address) + " port=" + std::to_string(record.port);
  for (const auto& [key, value] : record.txt) {
    line += ' ' + key + '=' + value;
  }
  return line;
}

}  // namespace svp::exec::worker
