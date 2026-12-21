#pragma once

#include <GLFW/glfw3.h>

#include <array>
#include <cstdint>
#include <vector>

namespace rage {

struct ReplayFrame {
  std::uint64_t frameIndex{0};
  float deltaSeconds{0.0F};
  std::array<std::uint8_t, GLFW_KEY_LAST + 1> keys{};
  std::array<std::uint8_t, GLFW_MOUSE_BUTTON_LAST + 1> mouseButtons{};
  double cursorX{0.0};
  double cursorY{0.0};
};

class InputReplay final {
public:
  void beginRecording();
  void record(const ReplayFrame& frame);
  void stopRecording();
  void beginPlayback();
  [[nodiscard]] const ReplayFrame* next();
  void stopPlayback();
  void clear();

  [[nodiscard]] bool recording() const noexcept { return recording_; }
  [[nodiscard]] bool playing() const noexcept { return playing_; }
  [[nodiscard]] const std::vector<ReplayFrame>& frames() const noexcept { return frames_; }

private:
  std::vector<ReplayFrame> frames_;
  std::size_t playbackIndex_{0};
  bool recording_{false};
  bool playing_{false};
};

} // namespace rage
