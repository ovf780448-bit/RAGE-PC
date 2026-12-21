#pragma once

#include <GLFW/glfw3.h>

#include <array>
#include <cstddef>

namespace rage {

class InputSystem final {
public:
  void poll(GLFWwindow* window);

  [[nodiscard]] bool keyDown(int key) const noexcept;
  [[nodiscard]] bool keyPressed(int key) const noexcept;
  [[nodiscard]] bool keyReleased(int key) const noexcept;
  [[nodiscard]] bool mouseDown(int button) const noexcept;
  [[nodiscard]] bool mousePressed(int button) const noexcept;
  [[nodiscard]] bool mouseReleased(int button) const noexcept;
  [[nodiscard]] double mouseX() const noexcept { return mouseX_; }
  [[nodiscard]] double mouseY() const noexcept { return mouseY_; }
  [[nodiscard]] double scrollX() const noexcept { return scrollX_; }
  [[nodiscard]] double scrollY() const noexcept { return scrollY_; }
  [[nodiscard]] bool gamepadConnected() const noexcept { return gamepadConnected_; }
  [[nodiscard]] bool gamepadButtonDown(int button) const noexcept;
  [[nodiscard]] float gamepadAxis(int axis) const noexcept;

private:
  std::array<bool, GLFW_KEY_LAST + 1> previousKeys_{};
  std::array<bool, GLFW_KEY_LAST + 1> currentKeys_{};
  std::array<bool, GLFW_MOUSE_BUTTON_LAST + 1> previousMouse_{};
  std::array<bool, GLFW_MOUSE_BUTTON_LAST + 1> currentMouse_{};
  std::array<bool, GLFW_GAMEPAD_BUTTON_LAST + 1> gamepadButtons_{};
  std::array<float, GLFW_GAMEPAD_AXIS_LAST + 1> gamepadAxes_{};
  double mouseX_{0.0};
  double mouseY_{0.0};
  double scrollX_{0.0};
  double scrollY_{0.0};
  bool gamepadConnected_{false};
};

} // namespace rage
