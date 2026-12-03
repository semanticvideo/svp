#include "svp/exec/worker/worker_id_book.hpp"

namespace svp::exec::worker {

namespace {

// A hint file holds "<pairing id> <address>"; anything else is no hint.
std::string read_hint(const PairingDirectory& directory, const std::string& pairing_id) {
  try {
    const std::optional<std::string> bytes = directory.read(pairing_id);
    const std::string prefix = pairing_id + " ";
    if (bytes && bytes->size() > prefix.size() && bytes->starts_with(prefix)) {
      return bytes->substr(prefix.size());
    }
  } catch (const std::exception&) {
  }
  return {};
}

}  // namespace

WorkerIdBook::WorkerIdBook(PairingDirectory directory)
    : directory_(std::move(directory)),
      addresses_directory_(directory_.path().parent_path() / "PeerAddresses") {}

void WorkerIdBook::load_once() {
  if (loaded_) {
    return;
  }
  loaded_ = true;
  try {
    for (const CoordinatorPairingRecord& record : load_coordinator_pairings(directory_)) {
      if (!record.worker.worker_id.empty()) {
        ids_[record.key.pairing_id] = record.worker.worker_id;
      }
      // Only a pairing that has a record is remembered.
      if (std::string address = read_hint(addresses_directory_, record.key.pairing_id);
          !address.empty()) {
        addresses_[record.key.pairing_id] = std::move(address);
      }
    }
  } catch (const std::exception&) {
    // An unreadable store finds workers by pairing id, as before.
  }
}

std::string WorkerIdBook::worker_id_of(const std::string& pairing_id) {
  const std::lock_guard lock(mutex_);
  load_once();
  const auto found = ids_.find(pairing_id);
  return found == ids_.end() ? std::string() : found->second;
}

void WorkerIdBook::learn(const std::string& pairing_id, const std::string& worker_id) {
  if (worker_id.empty()) {
    return;
  }
  const std::lock_guard lock(mutex_);
  load_once();
  if (ids_[pairing_id] == worker_id) {
    return;
  }
  ids_[pairing_id] = worker_id;
  try {
    const std::optional<std::string> bytes = directory_.read(pairing_id);
    if (!bytes) {
      return;
    }
    CoordinatorPairingRecord record = decode_coordinator_pairing(*bytes);
    if (record.worker.worker_id != worker_id) {
      record.worker.worker_id = worker_id;
      directory_.write(pairing_id, encode_coordinator_pairing(record));
    }
  } catch (const std::exception&) {
    // The record keeps what it had; this process knows the id anyway.
  }
}

std::string WorkerIdBook::last_address_of(const std::string& pairing_id) {
  const std::lock_guard lock(mutex_);
  load_once();
  const auto found = addresses_.find(pairing_id);
  return found == addresses_.end() ? std::string() : found->second;
}

std::set<std::string> WorkerIdBook::addresses_other_than(const std::string& pairing_id) {
  const std::lock_guard lock(mutex_);
  load_once();
  std::set<std::string> others;
  for (const auto& [id, address] : addresses_) {
    if (id != pairing_id) {
      others.insert(address);
    }
  }
  return others;
}

void WorkerIdBook::learn_address(const std::string& pairing_id, const std::string& address) {
  if (address.empty()) {
    return;
  }
  // The hint is a file of its own, never part of the pairing record, which
  // other builds must load unchanged. One writer at a time within the
  // process; the file is replaced atomically.
  const std::lock_guard lock(mutex_);
  load_once();
  if (addresses_[pairing_id] == address) {
    return;
  }
  addresses_[pairing_id] = address;
  try {
    // A pairing without a record (removed, or never stored) leaves no file.
    if (directory_.read(pairing_id)) {
      addresses_directory_.write(pairing_id, pairing_id + " " + address);
    }
  } catch (const std::exception&) {
    // Best effort; this process knows the address anyway.
  }
}

void forget_peer_address(const PairingDirectory& pairings, const std::string& pairing_id) {
  PairingDirectory(pairings.path().parent_path() / "PeerAddresses").remove(pairing_id);
}

void use_address_book(remote::RemoteConnectorOptions& options, WorkerIdBook& book) {
  const std::string pairing_id = options.pairing.pairing_id;
  options.addresses.last = [&book, pairing_id] { return book.last_address_of(pairing_id); };
  options.addresses.others = [&book, pairing_id] { return book.addresses_other_than(pairing_id); };
  options.addresses.learned = [&book, pairing_id](const std::string& address) {
    book.learn_address(pairing_id, address);
  };
}

WorkerIdBook& default_worker_id_book() {
  static WorkerIdBook book{PairingDirectory(default_coordinator_pairings_dir())};
  return book;
}

}  // namespace svp::exec::worker
