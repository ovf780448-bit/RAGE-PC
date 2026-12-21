#include "core/JobSystem.hpp"

#include <algorithm>

namespace rage {

JobSystem::JobSystem(std::size_t workerCount) {
  if (workerCount == 0) {
    const auto hardware = std::thread::hardware_concurrency();
    workerCount = hardware > 1 ? static_cast<std::size_t>(hardware - 1U) : 1U;
  }
  workerCount = std::clamp<std::size_t>(workerCount, 1U, 32U);
  workers_.reserve(workerCount);
  for (std::size_t i = 0; i < workerCount; ++i) {
    workers_.emplace_back([this]() { workerLoop(); });
  }
}

JobSystem::~JobSystem() {
  shutdown();
}

void JobSystem::workerLoop() {
  for (;;) {
    std::function<void()> job;
    {
      std::unique_lock lock(mutex_);
      condition_.wait(lock, [this]() { return stopping_ || !jobs_.empty(); });
      if (stopping_ && jobs_.empty()) return;
      job = std::move(jobs_.front());
      jobs_.pop();
      ++activeJobs_;
    }

    job();

    {
      std::lock_guard lock(mutex_);
      --activeJobs_;
      if (jobs_.empty() && activeJobs_ == 0) idleCondition_.notify_all();
    }
  }
}

void JobSystem::waitIdle() {
  std::unique_lock lock(mutex_);
  idleCondition_.wait(lock, [this]() { return jobs_.empty() && activeJobs_ == 0; });
}

void JobSystem::shutdown() {
  {
    std::lock_guard lock(mutex_);
    if (stopping_) return;
    stopping_ = true;
  }
  condition_.notify_all();
  for (auto& worker : workers_) {
    if (worker.joinable()) worker.join();
  }
  workers_.clear();
}

} // namespace rage
