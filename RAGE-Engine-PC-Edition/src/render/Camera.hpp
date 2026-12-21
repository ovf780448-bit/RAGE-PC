#pragma once
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
namespace rage {
class Camera final {
public:
  void update(GLFWwindow* window, float deltaSeconds, bool allowKeyboard,
              bool allowViewportMouse, float scrollDelta, const glm::vec3& focusPoint,
              float focusRadius);
  [[nodiscard]] glm::mat4 viewProjection(float aspectRatio) const;
  [[nodiscard]] static float focusDistanceForRadius(float radius);
  [[nodiscard]] static float minimumOrbitDistanceForRadius(float radius);
  [[nodiscard]] const glm::vec3& position() const { return position_; }
  [[nodiscard]] const glm::vec3& forward() const { return front_; }
  [[nodiscard]] const glm::vec3& up() const { return up_; }
  [[nodiscard]] glm::vec3 right() const { return glm::normalize(glm::cross(front_, up_)); }
private:
  enum class DragMode { None, FreeLook, Orbit, Pan };
  void updateDirection();
  glm::vec3 position_{4.0F,2.8F,5.0F}, front_{-0.55F,-0.25F,-0.79F}, up_{0,1,0};
  glm::vec3 target_{0,0,0};
  float yawDegrees_{-124.0F}, pitchDegrees_{-15.0F}, movementSpeed_{4.5F};
  float mouseSensitivity_{0.12F}, orbitDistance_{7.0F};
  float focusRadius_{1.7320508F};
  double lastMouseX_{0}, lastMouseY_{0};
  DragMode dragMode_{DragMode::None};
  bool mouseCaptured_{false}, firstMouseSample_{true}, focusKeyWasDown_{false};
};
} // namespace rage
