#include "render/Camera.hpp"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace rage {

void Camera::updateDirection() {
  const float yaw = glm::radians(yawDegrees_);
  const float pitch = glm::radians(pitchDegrees_);
  front_ = glm::normalize(glm::vec3{
    std::cos(yaw) * std::cos(pitch),
    std::sin(pitch),
    std::sin(yaw) * std::cos(pitch)
  });
}

float Camera::focusDistanceForRadius(float radius) {
  const float safeRadius = std::isfinite(radius) ? std::clamp(radius, 0.1F, 10000.0F) : 1.7320508F;
  return std::clamp(safeRadius * 2.25F, 2.0F, 500.0F);
}

float Camera::minimumOrbitDistanceForRadius(float radius) {
  const float safeRadius = std::isfinite(radius) ? std::clamp(radius, 0.1F, 10000.0F) : 1.7320508F;
  // Keep the camera outside the selected object's bounding sphere. The old
  // 0.12 multiplier allowed the camera to enter large meshes, producing the
  // zoomed, clipped polygon view seen in the editor screenshot.
  return std::clamp(std::max(0.75F, safeRadius * 1.15F), 0.75F, 500.0F);
}

void Camera::update(GLFWwindow* window, float deltaSeconds, bool allowKeyboard,
                    bool allowViewportMouse, float scrollDelta,
                    const glm::vec3& focusPoint, float focusRadius) {
  if (!window) return;

  const float dt = std::clamp(deltaSeconds, 0.0F, 0.05F);
  // Keep the orbit collision radius synchronized with the current selection or
  // whole-scene bounds. Previously this value changed only when F was pressed,
  // so the wheel could still move through a newly selected large mesh.
  focusRadius_ = std::isfinite(focusRadius)
    ? std::clamp(focusRadius, 0.1F, 10000.0F) : 1.7320508F;
  const bool middle = allowViewportMouse &&
    glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;
  const bool rightButton = allowViewportMouse &&
    glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
  const bool shift = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
                     glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
  const bool control = glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS ||
                       glfwGetKey(window, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS;

  const bool focus = allowKeyboard && glfwGetKey(window, GLFW_KEY_F) == GLFW_PRESS;
  if (focus && !focusKeyWasDown_) {
    orbitDistance_ = focusDistanceForRadius(focusRadius_);
    target_ = focusPoint;
    position_ = target_ - front_ * orbitDistance_;
  }
  focusKeyWasDown_ = focus;

  // Free-fly navigation: WASD moves in the camera's facing plane/direction.
  // E/Q are independent vertical controls. Shift accelerates; Ctrl is precision speed.
  if (allowKeyboard && !middle) {
    float speed = movementSpeed_ * dt;
    if (shift) speed *= 3.0F;
    if (control) speed *= 0.25F;

    const glm::vec3 right = glm::normalize(glm::cross(front_, up_));
    bool moved = false;
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) {
      position_ += front_ * speed;
      moved = true;
    }
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) {
      position_ -= front_ * speed;
      moved = true;
    }
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) {
      position_ += right * speed;
      moved = true;
    }
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) {
      position_ -= right * speed;
      moved = true;
    }
    if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) {
      position_ += up_ * speed;
      moved = true;
    }
    if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) {
      position_ -= up_ * speed;
      moved = true;
    }
    if (moved) target_ = position_ + front_ * orbitDistance_;
  }

  DragMode requested = DragMode::None;
  if (rightButton) {
    requested = DragMode::FreeLook;
  } else if (middle) {
    requested = shift ? DragMode::Pan : DragMode::Orbit;
  }

  if (requested != dragMode_) {
    dragMode_ = requested;
    firstMouseSample_ = true;
    if (dragMode_ != DragMode::None) {
      mouseCaptured_ = true;
      glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    } else if (mouseCaptured_) {
      mouseCaptured_ = false;
      glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
  }

  if (dragMode_ != DragMode::None) {
    double mouseX = 0.0;
    double mouseY = 0.0;
    glfwGetCursorPos(window, &mouseX, &mouseY);
    if (firstMouseSample_) {
      lastMouseX_ = mouseX;
      lastMouseY_ = mouseY;
      firstMouseSample_ = false;
    }

    const float deltaX = static_cast<float>(mouseX - lastMouseX_);
    const float deltaY = static_cast<float>(mouseY - lastMouseY_);
    lastMouseX_ = mouseX;
    lastMouseY_ = mouseY;

    if (dragMode_ == DragMode::FreeLook || dragMode_ == DragMode::Orbit) {
      yawDegrees_ += deltaX * mouseSensitivity_;
      pitchDegrees_ = std::clamp(
        pitchDegrees_ - deltaY * mouseSensitivity_, -88.0F, 88.0F);
      updateDirection();

      if (dragMode_ == DragMode::Orbit) {
        position_ = target_ - front_ * orbitDistance_;
      } else {
        target_ = position_ + front_ * orbitDistance_;
      }
    } else {
      const glm::vec3 right = glm::normalize(glm::cross(front_, up_));
      const glm::vec3 cameraUp = glm::normalize(glm::cross(right, front_));
      const glm::vec3 pan =
        (-right * deltaX + cameraUp * deltaY) * (orbitDistance_ * 0.0022F);
      target_ += pan;
      position_ += pan;
    }
  }

  if (allowViewportMouse && std::abs(scrollDelta) > 0.0001F) {
    // Bound trackpad spikes before applying exponential zoom.
    const float boundedScroll = std::clamp(scrollDelta, -3.0F, 3.0F);
    if (dragMode_ == DragMode::FreeLook) {
      const float dolly = boundedScroll * std::max(0.25F, orbitDistance_ * 0.05F);
      position_ += front_ * dolly;
      target_ = position_ + front_ * orbitDistance_;
    } else {
      orbitDistance_ = std::clamp(
        orbitDistance_ * std::exp(-boundedScroll * 0.09F),
        minimumOrbitDistanceForRadius(focusRadius_), 500.0F);
      position_ = target_ - front_ * orbitDistance_;
    }
  }
}

glm::mat4 Camera::viewProjection(float aspectRatio) const {
  const float aspect = std::max(aspectRatio, 0.01F);
  glm::mat4 projection =
    glm::perspective(glm::radians(60.0F), aspect, 0.1F, 1000.0F);
  projection[1][1] *= -1.0F;
  return projection * glm::lookAt(position_, position_ + front_, up_);
}

} // namespace rage
