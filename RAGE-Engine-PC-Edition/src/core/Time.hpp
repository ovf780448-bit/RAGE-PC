#pragma once

#include <cstdint>
#include <chrono>

namespace rage {

class FrameClock final {
public:
  using Clock = std::chrono::steady_clock;

  explicit FrameClock(float maximumDeltaSeconds = 0.25F);
  void reset();
  float tick();

  [[nodiscard]] float deltaSeconds() const noexcept { return deltaSeconds_; }
  [[nodiscard]] double elapsedSeconds() const noexcept { return elapsedSeconds_; }
  [[nodiscard]] double framesPerSecond() const noexcept { return deltaSeconds_ > 0.0F ? 1.0 / deltaSeconds_ : 0.0; }
  [[nodiscard]] std::uint64_t frameCount() const noexcept { return frameCount_; }
  void setMaximumDeltaSeconds(float maximum) noexcept;

private:
  Clock::time_point previous_{};
  float deltaSeconds_{0.0F};
  float maximumDeltaSeconds_{0.25F};
  double elapsedSeconds_{0.0};
  std::uint64_t frameCount_{0};
  bool started_{false};
};

} // namespace rage
