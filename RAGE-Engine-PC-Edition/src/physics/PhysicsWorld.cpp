#include "physics/PhysicsWorld.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace rage {

PhysicsWorld::PhysicsWorld(glm::vec3 gravity) : gravity_(gravity) {}

PhysicsBodyHandle PhysicsWorld::createSphere(const RigidBody3D& source) {
  RigidBody3D value = source;
  value.radius = std::max(value.radius, 0.001F);
  value.mass = std::max(value.mass, 0.001F);
  value.restitution = std::clamp(value.restitution, 0.0F, 1.0F);
  const std::uint32_t id = nextId_++;
  bodies_.emplace(id, value);
  return {id};
}

bool PhysicsWorld::destroyBody(PhysicsBodyHandle handle) {
  return handle && bodies_.erase(handle.id) > 0;
}

RigidBody3D* PhysicsWorld::body(PhysicsBodyHandle handle) {
  const auto found = bodies_.find(handle.id);
  return found == bodies_.end() ? nullptr : &found->second;
}

const RigidBody3D* PhysicsWorld::body(PhysicsBodyHandle handle) const {
  const auto found = bodies_.find(handle.id);
  return found == bodies_.end() ? nullptr : &found->second;
}

bool PhysicsWorld::applyForce(PhysicsBodyHandle handle, const glm::vec3& force) {
  auto* target = body(handle);
  if (!target || !target->dynamic) return false;
  target->accumulatedForce += force;
  return true;
}

void PhysicsWorld::step(float deltaSeconds) {
  const float safeDelta = std::clamp(deltaSeconds, 0.0F, 0.25F);
  constexpr float maxStep = 1.0F / 60.0F;
  float remaining = safeDelta;
  while (remaining > 0.000001F) {
    const float substep = std::min(remaining, maxStep);
    simulateSubstep(substep);
    remaining -= substep;
  }
}

void PhysicsWorld::simulateSubstep(float deltaSeconds) {
  for (auto& [id, value] : bodies_) {
    (void)id;
    if (!value.dynamic) continue;
    const glm::vec3 acceleration = gravity_ + value.accumulatedForce / value.mass;
    value.velocity += acceleration * deltaSeconds;
    value.position += value.velocity * deltaSeconds;
    value.accumulatedForce = glm::vec3(0.0F);

    // Baseline infinite ground plane at world Y=0.
    if (value.position.y < value.radius) {
      value.position.y = value.radius;
      if (value.velocity.y < 0.0F) {
        value.velocity.y = -value.velocity.y * value.restitution;
      }
      value.velocity.x *= 0.995F;
      value.velocity.z *= 0.995F;
    }
  }

  // Deterministic sphere/sphere resolution in stable entity-ID order.
  for (auto first = bodies_.begin(); first != bodies_.end(); ++first) {
    for (auto second = std::next(first); second != bodies_.end(); ++second) {
      RigidBody3D& a = first->second;
      RigidBody3D& b = second->second;
      if (!a.dynamic && !b.dynamic) continue;

      const glm::vec3 delta = b.position - a.position;
      const float distanceSquared = glm::dot(delta, delta);
      const float minimumDistance = a.radius + b.radius;
      if (distanceSquared >= minimumDistance * minimumDistance) continue;

      const float distance = std::sqrt(std::max(distanceSquared, 0.000001F));
      const glm::vec3 normal = distanceSquared > 0.000001F
        ? delta / distance : glm::vec3(0.0F, 1.0F, 0.0F);
      const float inverseMassA = a.dynamic ? 1.0F / a.mass : 0.0F;
      const float inverseMassB = b.dynamic ? 1.0F / b.mass : 0.0F;
      const float inverseMassSum = inverseMassA + inverseMassB;
      if (inverseMassSum <= 0.0F) continue;

      const float penetration = minimumDistance - distance;
      const glm::vec3 correction = normal * (penetration / inverseMassSum * 0.8F);
      if (a.dynamic) a.position -= correction * inverseMassA;
      if (b.dynamic) b.position += correction * inverseMassB;

      const glm::vec3 relativeVelocity = b.velocity - a.velocity;
      const float separatingSpeed = glm::dot(relativeVelocity, normal);
      if (separatingSpeed >= 0.0F) continue;
      const float restitution = std::min(a.restitution, b.restitution);
      const float impulseMagnitude = -(1.0F + restitution) * separatingSpeed / inverseMassSum;
      const glm::vec3 impulse = normal * impulseMagnitude;
      if (a.dynamic) a.velocity -= impulse * inverseMassA;
      if (b.dynamic) b.velocity += impulse * inverseMassB;
    }
  }
}

std::optional<RaycastHit> PhysicsWorld::raycast(
    const glm::vec3& origin, const glm::vec3& direction, float maximumDistance) const {
  if (maximumDistance <= 0.0F || glm::dot(direction, direction) < 0.000001F) return std::nullopt;
  const glm::vec3 ray = glm::normalize(direction);
  float closest = maximumDistance;
  std::optional<RaycastHit> result;

  for (const auto& [id, value] : bodies_) {
    const glm::vec3 offset = origin - value.position;
    const float b = glm::dot(offset, ray);
    const float c = glm::dot(offset, offset) - value.radius * value.radius;
    const float discriminant = b * b - c;
    if (discriminant < 0.0F) continue;
    const float root = std::sqrt(discriminant);
    float distance = -b - root;
    if (distance < 0.0F) distance = -b + root;
    if (distance < 0.0F || distance > closest) continue;

    closest = distance;
    const glm::vec3 point = origin + ray * distance;
    result = RaycastHit{{id}, point, glm::normalize(point - value.position), distance};
  }
  return result;
}

} // namespace rage
