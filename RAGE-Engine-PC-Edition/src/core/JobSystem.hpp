#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <future>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace rage {

class JobSystem final {
public:
  explicit JobSystem(std::size_t workerCount = 0);
  ~JobSystem();

  JobSystem(const JobSystem&) = delete;
  JobSystem& operator=(const JobSystem&) = delete;

  template <class Function, class... Args>
  auto submit(Function&& function, Args&&... args)
      -> std::future<std::invoke_result_t<Function, Args...>> {
    using Result = std::invoke_result_t<Function, Args...>;
    auto task = std::make_shared<std::packaged_task<Result()>>(
      std::bind(std::forward<Function>(function), std::forward<Args>(args)...));
    auto future = task->get_future();
    {
      std::lock_guard lock(mutex_);
      if (stopping_) throw std::runtime_error("Cannot submit a job after shutdown.");
      jobs_.emplace([task]() { (*task)(); });
    }
    condition_.notify_one();
    return future;
  }

  void waitIdle();
  void shutdown();
  [[nodiscard]] std::size_t workerCount() const noexcept { return workers_.size(); }

private:
  void workerLoop();

  mutable std::mutex mutex_;
  std::condition_variable condition_;
  std::condition_variable idleCondition_;
  std::queue<std::function<void()>> jobs_;
  std::vector<std::thread> workers_;
  std::size_t activeJobs_{0};
  bool stopping_{false};
};

} // namespace rage
