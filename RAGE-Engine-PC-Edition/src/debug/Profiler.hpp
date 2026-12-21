#pragma once

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace rage {

struct ProfileSample {
  std::string name;
  std::uint64_t calls{0};
  double totalMilliseconds{0.0};
  double minimumMilliseconds{0.0};
  double maximumMilliseconds{0.0};
  [[nodiscard]] double averageMilliseconds() const noexcept {
    return calls > 0 ? totalMilliseconds / static_cast<double>(calls) : 0.0;
  }
};

class Profiler final {
public:
  void record(const std::string& name, double milliseconds);
  [[nodiscard]] std::vector<ProfileSample> snapshot() const;
  void reset();

private:
  mutable std::mutex mutex_;
  std::unordered_map<std::string, ProfileSample> samples_;
};

class ScopedProfileSample final {
public:
  ScopedProfileSample(Profiler& profiler, std::string name);
  ~ScopedProfileSample();
  ScopedProfileSample(const ScopedProfileSample&) = delete;
  ScopedProfileSample& operator=(const ScopedProfileSample&) = delete;

private:
  Profiler& profiler_;
  std::string name_;
  std::chrono::steady_clock::time_point start_;
};

} // namespace rage
