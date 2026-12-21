#pragma once

#include <glm/glm.hpp>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace rage {

struct PhysicsBodyHandle {
  std::uint32_t id{0};
  [[nodiscard]] explicit operator bool() const noexcept { return id != 0; }
};

struct RigidBody3D {
  glm::vec3 position{0.0F};
  glm::vec3 velocity{0.0F};
  glm::vec3 accumulatedForce{0.0F};
  float radius{0.5F};
  float mass{1.0F};
  float restitution{0.05F};
  bool dynamic{true};
};

struct RaycastHit {
  PhysicsBodyHandle body;
  glm::vec3 point{0.0F};
  glm::vec3 normal{0.0F, 1.0F, 0.0F};
  float distance{0.0F};
};

class PhysicsWorld final {
public:
  explicit PhysicsWorld(glm::vec3 gravity = {0.0F, -9.81F, 0.0F});

  PhysicsBodyHandle createSphere(const RigidBody3D& body);
  bool destroyBody(PhysicsBodyHandle handle);
  RigidBody3D* body(PhysicsBodyHandle handle);
  const RigidBody3D* body(PhysicsBodyHandle handle) const;
  bool applyForce(PhysicsBodyHandle handle, const glm::vec3& force);
  void step(float deltaSeconds);

  [[nodiscard]] std::optional<RaycastHit> raycast(
    const glm::vec3& origin, const glm::vec3& direction, float maximumDistance) const;
  [[nodiscard]] std::size_t bodyCount() const noexcept { return bodies_.size(); }
  void setGravity(const glm::vec3& gravity) noexcept { gravity_ = gravity; }
  [[nodiscard]] const glm::vec3& gravity() const noexcept { return gravity_; }

private:
  void simulateSubstep(float deltaSeconds);

  glm::vec3 gravity_;
  std::map<std::uint32_t, RigidBody3D> bodies_;
  std::uint32_t nextId_{1};
};

} // namespace rage
