#include "platform/InputSystem.hpp"

#include <algorithm>

namespace rage {

void InputSystem::poll(GLFWwindow* window) {
  if (!window) return;

  previousKeys_ = currentKeys_;
  previousMouse_ = currentMouse_;
  for (int key = 0; key <= GLFW_KEY_LAST; ++key) {
    currentKeys_[static_cast<std::size_t>(key)] = glfwGetKey(window, key) == GLFW_PRESS;
  }
  for (int button = 0; button <= GLFW_MOUSE_BUTTON_LAST; ++button) {
    currentMouse_[static_cast<std::size_t>(button)] = glfwGetMouseButton(window, button) == GLFW_PRESS;
  }

  glfwGetCursorPos(window, &mouseX_, &mouseY_);
  scrollX_ = 0.0;
  scrollY_ = 0.0;

  gamepadButtons_.fill(false);
  gamepadAxes_.fill(0.0F);
  GLFWgamepadstate state{};
  gamepadConnected_ = glfwJoystickIsGamepad(GLFW_JOYSTICK_1) == GLFW_TRUE &&
                      glfwGetGamepadState(GLFW_JOYSTICK_1, &state) == GLFW_TRUE;
  if (gamepadConnected_) {
    for (std::size_t i = 0; i < gamepadButtons_.size(); ++i) {
      gamepadButtons_[i] = state.buttons[i] == GLFW_PRESS;
    }
    std::copy(std::begin(state.axes), std::end(state.axes), gamepadAxes_.begin());
  }
}

bool InputSystem::keyDown(int key) const noexcept {
  return key >= 0 && key <= GLFW_KEY_LAST && currentKeys_[static_cast<std::size_t>(key)];
}
bool InputSystem::keyPressed(int key) const noexcept {
  return key >= 0 && key <= GLFW_KEY_LAST &&
         currentKeys_[static_cast<std::size_t>(key)] && !previousKeys_[static_cast<std::size_t>(key)];
}
bool InputSystem::keyReleased(int key) const noexcept {
  return key >= 0 && key <= GLFW_KEY_LAST &&
         !currentKeys_[static_cast<std::size_t>(key)] && previousKeys_[static_cast<std::size_t>(key)];
}
bool InputSystem::mouseDown(int button) const noexcept {
  return button >= 0 && button <= GLFW_MOUSE_BUTTON_LAST && currentMouse_[static_cast<std::size_t>(button)];
}
bool InputSystem::mousePressed(int button) const noexcept {
  return button >= 0 && button <= GLFW_MOUSE_BUTTON_LAST &&
         currentMouse_[static_cast<std::size_t>(button)] && !previousMouse_[static_cast<std::size_t>(button)];
}
bool InputSystem::mouseReleased(int button) const noexcept {
  return button >= 0 && button <= GLFW_MOUSE_BUTTON_LAST &&
         !currentMouse_[static_cast<std::size_t>(button)] && previousMouse_[static_cast<std::size_t>(button)];
}
bool InputSystem::gamepadButtonDown(int button) const noexcept {
  return button >= 0 && button <= GLFW_GAMEPAD_BUTTON_LAST &&
         gamepadButtons_[static_cast<std::size_t>(button)];
}
float InputSystem::gamepadAxis(int axis) const noexcept {
  return axis >= 0 && axis <= GLFW_GAMEPAD_AXIS_LAST
    ? gamepadAxes_[static_cast<std::size_t>(axis)] : 0.0F;
}

} // namespace rage
