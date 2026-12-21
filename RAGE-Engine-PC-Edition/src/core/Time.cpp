#include "core/Time.hpp"

#include <algorithm>

namespace rage {

FrameClock::FrameClock(float maximumDeltaSeconds) {
  setMaximumDeltaSeconds(maximumDeltaSeconds);
  reset();
}

void FrameClock::reset() {
  previous_ = Clock::now();
  deltaSeconds_ = 0.0F;
  elapsedSeconds_ = 0.0;
  frameCount_ = 0;
  started_ = true;
}

void FrameClock::setMaximumDeltaSeconds(float maximum) noexcept {
  maximumDeltaSeconds_ = std::clamp(maximum, 0.001F, 2.0F);
}

float FrameClock::tick() {
  const auto now = Clock::now();
  if (!started_) {
    previous_ = now;
    started_ = true;
    return 0.0F;
  }
  const std::chrono::duration<float> elapsed = now - previous_;
  previous_ = now;
  deltaSeconds_ = std::clamp(elapsed.count(), 0.0F, maximumDeltaSeconds_);
  elapsedSeconds_ += static_cast<double>(deltaSeconds_);
  ++frameCount_;
  return deltaSeconds_;
}

} // namespace rage
