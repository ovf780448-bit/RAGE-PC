#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace rage {

struct BoundingSphere {
  glm::vec3 center{0.0F};
  float radius{0.0F};
};

class ViewFrustum final {
public:
  explicit ViewFrustum(const glm::mat4& viewProjection) {
    const glm::vec4 row0{viewProjection[0][0], viewProjection[1][0],
                         viewProjection[2][0], viewProjection[3][0]};
    const glm::vec4 row1{viewProjection[0][1], viewProjection[1][1],
                         viewProjection[2][1], viewProjection[3][1]};
    const glm::vec4 row2{viewProjection[0][2], viewProjection[1][2],
                         viewProjection[2][2], viewProjection[3][2]};
    const glm::vec4 row3{viewProjection[0][3], viewProjection[1][3],
                         viewProjection[2][3], viewProjection[3][3]};

    planes_[0] = normalize(row3 + row0); // left
    planes_[1] = normalize(row3 - row0); // right
    planes_[2] = normalize(row3 + row1); // bottom
    planes_[3] = normalize(row3 - row1); // top
    planes_[4] = normalize(row2);       // Vulkan near plane: z >= 0
    planes_[5] = normalize(row3 - row2); // far
  }

  [[nodiscard]] bool intersects(const BoundingSphere& sphere) const noexcept {
    for (const auto& plane : planes_) {
      const float distance = glm::dot(glm::vec3(plane), sphere.center) + plane.w;
      if (distance < -sphere.radius) return false;
    }
    return true;
  }

  [[nodiscard]] static BoundingSphere transformBounds(
      const glm::vec3& localMinimum, const glm::vec3& localMaximum,
      const glm::mat4& model) noexcept {
    const glm::vec3 localCenter = (localMinimum + localMaximum) * 0.5F;
    const float localRadius = glm::length(localMaximum - localCenter);
    const glm::mat3 basis(model);
    const float scaleX = glm::length(basis[0]);
    const float scaleY = glm::length(basis[1]);
    const float scaleZ = glm::length(basis[2]);
    const float maximumScale = (std::max)({scaleX, scaleY, scaleZ});
    return {
      glm::vec3(model * glm::vec4(localCenter, 1.0F)),
      localRadius * maximumScale
    };
  }

private:
  static glm::vec4 normalize(const glm::vec4& plane) noexcept {
    const float magnitude = glm::length(glm::vec3(plane));
    return magnitude > 0.000001F ? plane / magnitude : plane;
  }

  std::array<glm::vec4, 6> planes_{};
};

} // namespace rage
