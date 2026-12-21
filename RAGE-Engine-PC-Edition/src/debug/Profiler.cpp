#include "debug/Profiler.hpp"

#include <algorithm>
#include <utility>

namespace rage {

void Profiler::record(const std::string& name, double milliseconds) {
  if (name.empty()) return;
  const double safe = std::max(milliseconds, 0.0);
  std::lock_guard lock(mutex_);
  auto [it, inserted] = samples_.try_emplace(name);
  auto& sample = it->second;
  if (inserted) {
    sample.name = name;
    sample.minimumMilliseconds = safe;
    sample.maximumMilliseconds = safe;
  } else {
    sample.minimumMilliseconds = std::min(sample.minimumMilliseconds, safe);
    sample.maximumMilliseconds = std::max(sample.maximumMilliseconds, safe);
  }
  sample.totalMilliseconds += safe;
  ++sample.calls;
}

std::vector<ProfileSample> Profiler::snapshot() const {
  std::lock_guard lock(mutex_);
  std::vector<ProfileSample> result;
  result.reserve(samples_.size());
  for (const auto& [name, sample] : samples_) {
    (void)name;
    result.push_back(sample);
  }
  std::sort(result.begin(), result.end(),
    [](const ProfileSample& a, const ProfileSample& b) {
      return a.totalMilliseconds > b.totalMilliseconds;
    });
  return result;
}

void Profiler::reset() {
  std::lock_guard lock(mutex_);
  samples_.clear();
}

ScopedProfileSample::ScopedProfileSample(Profiler& profiler, std::string name)
  : profiler_(profiler), name_(std::move(name)), start_(std::chrono::steady_clock::now()) {}

ScopedProfileSample::~ScopedProfileSample() {
  const auto end = std::chrono::steady_clock::now();
  const double milliseconds = std::chrono::duration<double, std::milli>(end - start_).count();
  profiler_.record(name_, milliseconds);
}

} // namespace rage
