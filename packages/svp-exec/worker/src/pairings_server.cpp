#include "svp/exec/worker/pairings_server.hpp"

#include "svp/exec/remote/remote_error.hpp"
#include "svp/exec/remote/transport_policy.hpp"
#include "svp/exec/worker/advertised_records.hpp"
#include "svp/exec/worker/pairing_proof.hpp"
#include "svp/exec/worker/worker_error.hpp"

#include <exception>

namespace svp::exec::worker {

namespace remote = svp::exec::remote;

PairingsServer::PairingsServer(PairingsServerOptions options) : options_(std::move(options)) {}

PairingsServer::~PairingsServer() { stop(); }

std::string PairingsServer::resolve(const CoordinatorHello& hello,
                                    const std::vector<std::byte>& exporter) const {
  if (!hello.pairing) {
    throw WorkerError(WorkerErrorCode::refused,
                      "HELLO proves no pairing; this worker serves only coordinators that do");
  }
  remote::PairingKey key;
  {
    const std::lock_guard lock(mutex_);
    const auto found = keys_.find(hello.pairing->pairing_id);
    if (found == keys_.end()) {
      throw WorkerError(WorkerErrorCode::refused,
                        "HELLO names pairing `" + hello.pairing->pairing_id +
                            "`, which this worker does not serve");
    }
    key = found->second;
  }
  if (!verify_pairing_proof(*hello.pairing, exporter, key)) {
    throw WorkerError(WorkerErrorCode::refused,
                      "HELLO's proof for pairing `" + key.pairing_id + "` does not verify");
  }
  return key.pairing_id;
}

void PairingsServer::serve(remote::RemoteStream& stream, const remote::RemoteSessionInfo& info) {
  const std::vector<std::byte> exporter =
      stream.export_keying_material(kPairingProofExporterLabel, kPairingProofExporterBytes)
          .value_or(std::vector<std::byte>{});
  const CoordinatorResolver resolver = [this, exporter](const CoordinatorHello& hello) {
    return resolve(hello, exporter);
  };
  options_.serve(stream, info, resolver);
}

void PairingsServer::advertise_all(std::uint16_t port) {
  own_advertisement_.reset();
  pairing_advertisements_.clear();
  if (port == 0) {
    return;
  }
  own_advertisement_ = std::make_unique<remote::ServiceAdvertiser>(
      worker_advertisement(options_.service_name, options_.worker_id, port), options_.log);
}

void PairingsServer::open_or_replace_listener(const remote::PairingKey& first,
                                              const std::vector<remote::PairingKey>& accepted) {
  if (options_.before_listener_change) {
    options_.before_listener_change();
  }
  if (listener_) {
    listener_->replace_keys(first, accepted);
    return;
  }
  remote::RemoteListenerOptions listener_options;
  listener_options.pairing = first;
  listener_options.accepted_keys = accepted;
  listener_options.advertise = false;
  listener_options.transport = options_.transport;
  listener_options.port = options_.port;
  auto listener = std::make_unique<remote::RemoteListener>(
      listener_options,
      [this](remote::RemoteStream& stream, const remote::RemoteSessionInfo& info) {
        serve(stream, info);
      });
  listener->start();
  listener_ = std::move(listener);
}

void PairingsServer::stop_listeners(std::vector<std::unique_ptr<remote::RemoteListener>> listeners) {
  for (const std::unique_ptr<remote::RemoteListener>& listener : listeners) {
    listener->stop();
  }
}

void PairingsServer::retire_listener_locked() {
  if (listener_) {
    retired_.push_back(std::move(listener_));
  }
  own_advertisement_.reset();
  pairing_advertisements_.clear();
}

void PairingsServer::set_pairings(const std::vector<remote::PairingKey>& pairings) {
  std::vector<std::unique_ptr<remote::RemoteListener>> retired;
  std::exception_ptr failure;
  {
    const std::lock_guard changing(changing_);
    try {
      set_pairings_locked(pairings);
    } catch (...) {
      failure = std::current_exception();
    }
    retired.swap(retired_);
  }
  // Outside changing_: their sessions may change the relay tickets as they
  // end, and are waited for here.
  stop_listeners(std::move(retired));
  if (failure) {
    std::rethrow_exception(failure);
  }
}

void PairingsServer::set_pairings_locked(const std::vector<remote::PairingKey>& pairings) {
  if (stopping_) {
    return;
  }
  std::map<std::string, remote::PairingKey> wanted;
  for (const remote::PairingKey& key : pairings) {
    remote::validate_pairing_key(key);
    wanted[key.pairing_id] = key;
  }
  bool same = false;
  {
    const std::lock_guard lock(mutex_);
    same = wanted.size() == keys_.size() &&
           std::equal(wanted.begin(), wanted.end(), keys_.begin(), [](const auto& a, const auto& b) {
             return a.first == b.first && a.second.secret == b.second.secret;
           });
  }
  if (same && (listener_ || wanted.empty())) {
    return;
  }
  if (wanted.empty()) {
    retire_listener_locked();
    const std::lock_guard lock(mutex_);
    keys_.clear();
    return;
  }
  std::vector<remote::PairingKey> accepted;
  for (const auto& [id, key] : wanted) {
    accepted.push_back(key);
  }
  const remote::PairingKey first = accepted.front();
  accepted.erase(accepted.begin());
  std::map<std::string, remote::PairingKey> previous;
  {
    // New keys are known before the listener accepts them, removed ones
    // stay until it no longer does: a session never finds its key missing.
    const std::lock_guard lock(mutex_);
    previous = keys_;
    for (const auto& [id, key] : wanted) {
      keys_[id] = key;
    }
  }
  const std::uint16_t old_port = listener_ ? listener_->port() : 0;
  try {
    open_or_replace_listener(first, with_relay_keys(accepted));
  } catch (...) {
    // Nothing listens any more (replace_keys released the port first, or the
    // first start failed): forget the listener and the keys, so the next
    // set_pairings builds both again instead of finding them unchanged.
    retire_listener_locked();
    const std::lock_guard lock(mutex_);
    keys_ = previous;
    throw;
  }
  {
    const std::lock_guard lock(mutex_);
    keys_ = wanted;
  }
  const std::uint16_t port = listener_->port();
  if (port != old_port) {
    advertise_all(port);
  }
  if (!options_.advertise_each_pairing) {
    return;
  }
  for (auto iterator = pairing_advertisements_.begin();
       iterator != pairing_advertisements_.end();) {
    iterator = wanted.contains(iterator->first) ? std::next(iterator)
                                                : pairing_advertisements_.erase(iterator);
  }
  for (const auto& [id, key] : wanted) {
    if (!pairing_advertisements_.contains(id)) {
      pairing_advertisements_.emplace(
          id, std::make_unique<remote::ServiceAdvertiser>(
                  pairing_advertisement(id, options_.worker_id, port), options_.log));
    }
  }
}

std::vector<remote::PairingKey> PairingsServer::with_relay_keys(
    std::vector<remote::PairingKey> accepted) const {
  accepted.insert(accepted.end(), relay_keys_.begin(), relay_keys_.end());
  return accepted;
}

std::uint16_t PairingsServer::set_relay_keys(const std::vector<remote::PairingKey>& tickets) {
  const std::lock_guard changing(changing_);
  for (const remote::PairingKey& ticket : tickets) {
    remote::validate_pairing_key(ticket);
  }
  if (stopping_) {
    throw remote::RemoteTransportError(remote::RemoteErrorCode::listener_failed,
                                       "this worker is stopping");
  }
  std::vector<remote::PairingKey> accepted;
  {
    const std::lock_guard lock(mutex_);
    for (const auto& [id, key] : keys_) {
      accepted.push_back(key);
    }
  }
  if (!listener_ || accepted.empty()) {
    throw remote::RemoteTransportError(remote::RemoteErrorCode::listener_failed,
                                       "this worker serves no pairing, so nothing listens");
  }
  const remote::PairingKey first = accepted.front();
  accepted.erase(accepted.begin());
  accepted.insert(accepted.end(), tickets.begin(), tickets.end());
  const std::uint16_t old_port = listener_->port();
  try {
    open_or_replace_listener(first, accepted);
  } catch (...) {
    // As in set_pairings: nothing listens any more; without a listener the
    // next set_pairings opens one again. It is stopped from there, never
    // from this session's thread. The tickets it then accepts are the ones
    // both before and after this change: a ticket being added was not taken
    // (source_relays.hpp drops it), one being removed is gone either way.
    retire_listener_locked();
    std::vector<remote::PairingKey> kept;
    for (const remote::PairingKey& held : relay_keys_) {
      for (const remote::PairingKey& ticket : tickets) {
        if (held.pairing_id == ticket.pairing_id) {
          kept.push_back(held);
          break;
        }
      }
    }
    relay_keys_ = std::move(kept);
    throw;
  }
  relay_keys_ = tickets;
  const std::uint16_t port = listener_->port();
  if (port != old_port) {
    advertise_all(port);
    if (options_.advertise_each_pairing) {
      pairing_advertisements_.clear();
      const std::lock_guard lock(mutex_);
      for (const auto& [id, key] : keys_) {
        pairing_advertisements_.emplace(
            id, std::make_unique<remote::ServiceAdvertiser>(
                    pairing_advertisement(id, options_.worker_id, port), options_.log));
      }
    }
  }
  return port;
}

std::uint16_t PairingsServer::port() const {
  const std::lock_guard changing(changing_);
  return listener_ ? listener_->port() : 0;
}

std::size_t PairingsServer::pairing_count() const {
  const std::lock_guard lock(mutex_);
  return keys_.size();
}

std::size_t PairingsServer::sessions_started() const {
  const std::lock_guard changing(changing_);
  return listener_ ? listener_->sessions_started() : 0;
}

std::vector<std::string> PairingsServer::advertised_instances() const {
  const std::lock_guard changing(changing_);
  std::vector<std::string> names;
  if (own_advertisement_) {
    names.push_back(own_advertisement_->advertisement().name);
  }
  for (const auto& [id, advertiser] : pairing_advertisements_) {
    names.push_back(id);
  }
  return names;
}

bool PairingsServer::wait_advertised(std::chrono::milliseconds timeout) const {
  const std::lock_guard changing(changing_);
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  const auto left = [&] {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now());
  };
  if (own_advertisement_ && !own_advertisement_->wait_registered(left())) {
    return false;
  }
  for (const auto& [id, advertiser] : pairing_advertisements_) {
    if (!advertiser->wait_registered(left())) {
      return false;
    }
  }
  return true;
}

void PairingsServer::stop() {
  std::vector<std::unique_ptr<remote::RemoteListener>> stopping;
  {
    const std::lock_guard changing(changing_);
    stopping_ = true;
    retire_listener_locked();
    stopping.swap(retired_);
  }
  // Outside changing_, as in set_pairings.
  stop_listeners(std::move(stopping));
}

}  // namespace svp::exec::worker
