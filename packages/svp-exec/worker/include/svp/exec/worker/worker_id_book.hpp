#pragma once

// The coordinator's map from its pairings to their workers' ids
// (worker_identity.hpp): kept in each coordinator pairing record
// (pairing_store.hpp WorkerEndpoint::worker_id), learned from the HELLO_ACK
// of every session (AckObservingFrameReader, pairing_proof.hpp) and written
// back to the record when it changes, so discovery finds a worker by its own
// Bonjour instance (RemoteConnectorOptions::worker_id) from then on.
//
// The book also keeps where each pairing last answered: the memory behind the
// address lines of a peers file (remote/static_peers.hpp, RemoteConnectorOptions::
// addresses). Each is a 0600 file "<pairing id>.json" in a PeerAddresses
// directory beside the pairings, holding "<pairing id> <address>", so a pairing
// record is never rewritten for it and other builds load the records unchanged.
// Thread-safe within the process.

#include "svp/exec/remote/remote_connector.hpp"
#include "svp/exec/worker/pairing_store.hpp"

#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>

namespace svp::exec::worker {

class WorkerIdBook {
 public:
  explicit WorkerIdBook(PairingDirectory directory);

  // "" when not known (yet).
  [[nodiscard]] std::string worker_id_of(const std::string& pairing_id);
  // Remembers it, and rewrites the pairing's record when it holds another
  // id. A pairing without a record is remembered for this process only.
  void learn(const std::string& pairing_id, const std::string& worker_id);

  // "" when this pairing has not answered at an address yet.
  [[nodiscard]] std::string last_address_of(const std::string& pairing_id);
  // Where the other pairings last answered.
  [[nodiscard]] std::set<std::string> addresses_other_than(const std::string& pairing_id);
  // Remembers it, and replaces the pairing's file when it holds another
  // address. A pairing without a record is remembered for this process only.
  void learn_address(const std::string& pairing_id, const std::string& address);

 private:
  void load_once();

  PairingDirectory directory_;
  PairingDirectory addresses_directory_;
  std::mutex mutex_;
  bool loaded_ = false;
  std::map<std::string, std::string> ids_;
  std::map<std::string, std::string> addresses_;
};

// Deletes the remembered address of a pairing that is being removed (beside the
// record's own removal); no file is fine.
void forget_peer_address(const PairingDirectory& pairings, const std::string& pairing_id);

// Makes connectors built from `options` read and learn the address of
// options.pairing in `book`, which must outlive them.
void use_address_book(remote::RemoteConnectorOptions& options, WorkerIdBook& book);

// Over default_coordinator_pairings_dir().
[[nodiscard]] WorkerIdBook& default_worker_id_book();

}  // namespace svp::exec::worker
