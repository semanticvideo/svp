#include "fleet_executors.hpp"

#include "joining_executor.hpp"
#include "supply_measure.hpp"
#include "svp/builder/build_participation.hpp"
#include "svp/vision/tasks/ocr_frame_batch_parameters.hpp"
#include "svp/vision/tasks/track_window_parameters.hpp"

namespace svp::builder::workers {
namespace {

using namespace svp::exec;
using namespace svp::exec::worker;
using Remote = remote::RemoteExecutor;

struct Member {
  remote::PairingKey key;
  std::size_t index;
};

// An idle OCR session holds its models. Remember the session only if this
// worker actually ran a batch, and close it once all batches commit.
struct OcrSessions {
  std::vector<Remote*> opened;
  void release() const {
    for (Remote* remote : opened) (void)remote->close_idle_session();
  }
};

class FleetExecutors final : public DispatchedWorkerExecutors {
 public:
  explicit FleetExecutors(const WorkerPreparation& plan)
      : live_(plan.live), supplies_(plan.supplies), release_(plan.release),
        participation_(plan.participation) {
    for (const auto& record : plan.records) members_.push_back({record.key, members_.size()});
  }

  void attach(DistributedFleet& fleet, bool tracking, std::vector<std::unique_ptr<Executor>>& owners) {
    auto sessions = std::make_shared<OcrSessions>();
    for (const auto& member : members_) {
      owners.push_back(join(member, svp::vision::tasks::kOcrFrameBatchTaskType, supplies_, "", sessions));
      fleet.workers.push_back(owners.back().get());
      if (tracking) {
        owners.push_back(join(member, svp::vision::tasks::kTrackWindowTaskType, supplies_, ".tracking"));
        fleet.tracking_workers.push_back(owners.back().get());
      }
    }
    fleet.release_ocr_workers = [sessions] { sessions->release(); };
  }

  std::vector<std::unique_ptr<Executor>> make(std::string_view type) override {
    return make(type, {});
  }

  std::vector<std::unique_ptr<Executor>> make(
      std::string_view type, const std::vector<DispatchedInput>& inputs) override {
    auto supplies = std::make_shared<WorkerSupplies>(*supplies_);
    // A session repeats its supply check on reconnect. Audio and inline
    // text must never start another upload of a still-travelling video.
    if (!needs_video(type)) supplies->blobs.clear();
    for (const auto& input : inputs) {
      supplies->blobs.push_back(BlobSource{
          .ref = BlobRef{.blake3 = input.ref.blake3, .bytes = input.ref.bytes}, .file = input.file});
      release_->add_blob(supplies->blobs.back().ref);
    }
    std::vector<std::unique_ptr<Executor>> executors;
    for (const auto& member : members_) executors.push_back(join(member, type, supplies));
    return executors;
  }

  std::vector<DispatchedWorkerCapacity> capacities(std::string_view type) const override {
    std::vector<DispatchedWorkerCapacity> available;
    for (const auto& member : members_) {
      if (auto capacity = live_->capacity(member.index, type)) available.push_back(*capacity);
    }
    return available;
  }

  bool takes(std::string_view type) const override {
    return live_->may_offer(type);
  }

 private:
  std::unique_ptr<Executor> join(const Member& member, std::string_view task_type,
                                 std::shared_ptr<const WorkerSupplies> supplies,
                                 const std::string& suffix = {},
                                 std::shared_ptr<OcrSessions> sessions = {}) const {
    const std::string id = "worker." + member.key.pairing_id + suffix;
    const std::string type(task_type);
    if (participation_) participation_->worker_executor(id, member.key.pairing_id);
    return std::make_unique<JoiningExecutor>(
        live_, member.index, id, type,
        [member, id, type, supplies, sessions, participation = participation_](std::size_t slots) {
          auto remote = std::make_unique<Remote>(with_supplied_sessions(
              remote::RemoteExecutorOptions{.executor_id = id, .connector = {.pairing = member.key},
                                            .slots = slots},
              declaring_capacity(supplies, type, slots),
              [participation, pairing = member.key.pairing_id](const TransferStats& stats) {
                if (participation) participation->worker_supplied(pairing, worker_transfer_of(stats));
              }));
          if (sessions) sessions->opened.push_back(remote.get());
          supply_event("first_lease." + type, member.key.pairing_id);
          return remote;
        });
  }

  std::vector<Member> members_;
  std::shared_ptr<LiveWorkers> live_;
  std::shared_ptr<const WorkerSupplies> supplies_;
  std::shared_ptr<BuildBlobRelease> release_;
  std::shared_ptr<BuildParticipation> participation_;
};

}  // namespace

void attach_fleet_executors(const WorkerPreparation& plan, DistributedFleet& fleet,
                            std::vector<std::unique_ptr<svp::exec::Executor>>& owners) {
  auto executors = std::make_shared<FleetExecutors>(plan);
  executors->attach(fleet, plan.tracking.has_value(), owners);
  fleet.dispatched_workers = std::move(executors);
}

}  // namespace svp::builder::workers
