#pragma once

#include "live_workers.hpp"

namespace svp::builder::workers {

// The scheduler owns all calls into this adapter. A worker can join on any
// dispatch pass, including the existing idle wakeup. Opening a session or
// starting a lease timer before the inputs exist would turn supply delays
// into executor losses.
class JoiningExecutor final : public svp::exec::Executor {
 public:
  using Factory = std::function<std::unique_ptr<svp::exec::Executor>(std::size_t)>;

  JoiningExecutor(std::shared_ptr<LiveWorkers> workers, std::size_t index, std::string id,
                  std::string type, Factory make)
      : workers_(std::move(workers)), index_(index), id_(std::move(id)),
        type_(std::move(type)), make_(std::move(make)) {}

  std::string_view id() const override { return id_; }
  bool dynamic_capacity() const override { return true; }
  std::size_t slots() const override {
    auto capacity = workers_->capacity(index_, type_);
    if (!capacity) return 0;
    // A concurrent supply failure can withdraw future offers. Keep the
    // measured size for a lease already selected on this dispatch pass.
    offered_ = capacity->slots;
    return offered_;
  }
  bool accepts(const svp::exec::TaskSpec& spec) const override {
    return spec.task_type == type_ && slots() != 0;
  }
  void start(svp::exec::ExecutorEvents& events) override { events_ = &events; }
  void assign(const svp::exec::TaskSpec& spec, const svp::exec::Lease& lease) override {
    if (!inner_) {
      inner_ = make_(offered_);
      inner_->start(*events_);
    }
    inner_->assign(spec, lease);
  }
  void cancel(std::string_view lease) override { inner_->cancel(lease); }
  void lease_expired(std::string_view lease) override { inner_->lease_expired(lease); }
  void stop() override {
    if (inner_) inner_->stop();
  }

 private:
  std::shared_ptr<LiveWorkers> workers_;
  std::size_t index_;
  std::string id_;
  std::string type_;
  Factory make_;
  mutable std::size_t offered_ = 0;
  svp::exec::ExecutorEvents* events_ = nullptr;
  std::unique_ptr<svp::exec::Executor> inner_;
};

}  // namespace svp::builder::workers
