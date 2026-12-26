#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include <glm/glm.hpp>

namespace rage::render {

enum class PointShadowCubeFace : std::uint8_t {
  PositiveX = 0,
  NegativeX = 1,
  PositiveY = 2,
  NegativeY = 3,
  PositiveZ = 4,
  NegativeZ = 5
};

struct PointShadowFaceBasis {
  glm::vec3 direction{0.0F, 0.0F, 1.0F};
  glm::vec3 up{0.0F, -1.0F, 0.0F};
};

struct PointShadowFaceProjection {
  PointShadowCubeFace face{PointShadowCubeFace::PositiveZ};
  glm::vec2 uv{0.5F};
  float majorAxis{1.0F};
};

struct PointShadowSettings {
  std::uint32_t resolution{1024U};
  float nearPlane{0.05F};
  float farPlane{100.0F};
  float depthBias{0.02F}; // World-space distance, converted to radial-depth units at compare time.
  float pcfRadiusTexels{1.5F};
  std::uint32_t pcfSamples{16U};
};

inline PointShadowFaceBasis pointShadowFaceBasis(PointShadowCubeFace face) {
  // The up vectors keep all six 90-degree views aligned with hardware cube sampling:
  // +X/-X use -Y, +Y uses +Z, -Y uses -Z, and +/-Z use -Y.
  switch (face) {
    case PointShadowCubeFace::PositiveX: return {{ 1.0F,  0.0F,  0.0F}, {0.0F, -1.0F,  0.0F}};
    case PointShadowCubeFace::NegativeX: return {{-1.0F,  0.0F,  0.0F}, {0.0F, -1.0F,  0.0F}};
    case PointShadowCubeFace::PositiveY: return {{ 0.0F,  1.0F,  0.0F}, {0.0F,  0.0F,  1.0F}};
    case PointShadowCubeFace::NegativeY: return {{ 0.0F, -1.0F,  0.0F}, {0.0F,  0.0F, -1.0F}};
    case PointShadowCubeFace::PositiveZ: return {{ 0.0F,  0.0F,  1.0F}, {0.0F, -1.0F,  0.0F}};
    case PointShadowCubeFace::NegativeZ: return {{ 0.0F,  0.0F, -1.0F}, {0.0F, -1.0F,  0.0F}};
  }
  return {};
}

inline glm::vec3 safePointShadowDirection(const glm::vec3& direction) {
  const bool finite = std::isfinite(direction.x) && std::isfinite(direction.y) &&
                      std::isfinite(direction.z);
  if (!finite || glm::dot(direction, direction) < 1.0e-12F) {
    return {0.0F, 0.0F, 1.0F};
  }
  return glm::normalize(direction);
}

inline PointShadowFaceProjection pointShadowProjectDirection(const glm::vec3& inputDirection) {
  const glm::vec3 direction = safePointShadowDirection(inputDirection);
  const glm::vec3 magnitude = glm::abs(direction);
  PointShadowFaceProjection result{};

  // Stable tie-breaking (X, then Y, then Z) prevents a direction exactly on an
  // edge/corner from changing face due to tiny floating-point fluctuations.
  if (magnitude.x >= magnitude.y && magnitude.x >= magnitude.z) {
    result.majorAxis = magnitude.x;
    if (direction.x >= 0.0F) {
      result.face = PointShadowCubeFace::PositiveX;
      result.uv = {(-direction.z / result.majorAxis + 1.0F) * 0.5F,
                   (-direction.y / result.majorAxis + 1.0F) * 0.5F};
    } else {
      result.face = PointShadowCubeFace::NegativeX;
      result.uv = {( direction.z / result.majorAxis + 1.0F) * 0.5F,
                   (-direction.y / result.majorAxis + 1.0F) * 0.5F};
    }
  } else if (magnitude.y >= magnitude.z) {
    result.majorAxis = magnitude.y;
    if (direction.y >= 0.0F) {
      result.face = PointShadowCubeFace::PositiveY;
      result.uv = {( direction.x / result.majorAxis + 1.0F) * 0.5F,
                   ( direction.z / result.majorAxis + 1.0F) * 0.5F};
    } else {
      result.face = PointShadowCubeFace::NegativeY;
      result.uv = {( direction.x / result.majorAxis + 1.0F) * 0.5F,
                   (-direction.z / result.majorAxis + 1.0F) * 0.5F};
    }
  } else {
    result.majorAxis = magnitude.z;
    if (direction.z >= 0.0F) {
      result.face = PointShadowCubeFace::PositiveZ;
      result.uv = {( direction.x / result.majorAxis + 1.0F) * 0.5F,
                   (-direction.y / result.majorAxis + 1.0F) * 0.5F};
    } else {
      result.face = PointShadowCubeFace::NegativeZ;
      result.uv = {(-direction.x / result.majorAxis + 1.0F) * 0.5F,
                   (-direction.y / result.majorAxis + 1.0F) * 0.5F};
    }
  }
  return result;
}


inline PointShadowFaceProjection pointShadowProjectDirectionToFace(
    const glm::vec3& inputDirection, PointShadowCubeFace face) {
  const glm::vec3 direction = safePointShadowDirection(inputDirection);
  PointShadowFaceProjection result{};
  result.face = face;

  switch (face) {
    case PointShadowCubeFace::PositiveX: {
      result.majorAxis = std::max(std::abs(direction.x), 1.0e-8F);
      result.uv = {(-direction.z / result.majorAxis + 1.0F) * 0.5F,
                   (-direction.y / result.majorAxis + 1.0F) * 0.5F};
      break;
    }
    case PointShadowCubeFace::NegativeX: {
      result.majorAxis = std::max(std::abs(direction.x), 1.0e-8F);
      result.uv = {( direction.z / result.majorAxis + 1.0F) * 0.5F,
                   (-direction.y / result.majorAxis + 1.0F) * 0.5F};
      break;
    }
    case PointShadowCubeFace::PositiveY: {
      result.majorAxis = std::max(std::abs(direction.y), 1.0e-8F);
      result.uv = {( direction.x / result.majorAxis + 1.0F) * 0.5F,
                   ( direction.z / result.majorAxis + 1.0F) * 0.5F};
      break;
    }
    case PointShadowCubeFace::NegativeY: {
      result.majorAxis = std::max(std::abs(direction.y), 1.0e-8F);
      result.uv = {( direction.x / result.majorAxis + 1.0F) * 0.5F,
                   (-direction.z / result.majorAxis + 1.0F) * 0.5F};
      break;
    }
    case PointShadowCubeFace::PositiveZ: {
      result.majorAxis = std::max(std::abs(direction.z), 1.0e-8F);
      result.uv = {( direction.x / result.majorAxis + 1.0F) * 0.5F,
                   (-direction.y / result.majorAxis + 1.0F) * 0.5F};
      break;
    }
    case PointShadowCubeFace::NegativeZ: {
      result.majorAxis = std::max(std::abs(direction.z), 1.0e-8F);
      result.uv = {(-direction.x / result.majorAxis + 1.0F) * 0.5F,
                   (-direction.y / result.majorAxis + 1.0F) * 0.5F};
      break;
    }
  }
  return result;
}

inline constexpr std::uint32_t kPointShadowGuardBandTexels = 2U;

inline float pointShadowGuardBandSlope(std::uint32_t faceResolution,
                                       std::uint32_t guardBandTexels =
                                         kPointShadowGuardBandTexels) {
  const auto safeResolution = std::clamp(faceResolution, 1U, 16384U);
  const auto maximumGuard = safeResolution > 1U ? safeResolution / 4U : 0U;
  const auto safeGuard = std::min(guardBandTexels, maximumGuard);
  return (2.0F * static_cast<float>(safeGuard)) /
         static_cast<float>(safeResolution);
}

inline float pointShadowFaceFieldOfViewRadians(
    std::uint32_t faceResolution,
    std::uint32_t guardBandTexels = kPointShadowGuardBandTexels) {
  return 2.0F * std::atan(1.0F +
    pointShadowGuardBandSlope(faceResolution, guardBandTexels));
}

inline glm::vec2 pointShadowGuardedFaceUv(
    const glm::vec2& canonicalUv, std::uint32_t faceResolution,
    std::uint32_t guardBandTexels = kPointShadowGuardBandTexels) {
  const float scale = 1.0F +
    pointShadowGuardBandSlope(faceResolution, guardBandTexels);
  return glm::vec2(0.5F) + (canonicalUv - glm::vec2(0.5F)) / scale;
}

inline glm::vec3 pointShadowDirectionFromFaceUv(PointShadowCubeFace face,
                                                 const glm::vec2& uv) {
  const float s = uv.x * 2.0F - 1.0F;
  const float t = uv.y * 2.0F - 1.0F;
  glm::vec3 direction{};
  switch (face) {
    case PointShadowCubeFace::PositiveX: direction = { 1.0F, -t, -s}; break;
    case PointShadowCubeFace::NegativeX: direction = {-1.0F, -t,  s}; break;
    case PointShadowCubeFace::PositiveY: direction = { s,  1.0F,  t}; break;
    case PointShadowCubeFace::NegativeY: direction = { s, -1.0F, -t}; break;
    case PointShadowCubeFace::PositiveZ: direction = { s, -t,  1.0F}; break;
    case PointShadowCubeFace::NegativeZ: direction = {-s, -t, -1.0F}; break;
  }
  return safePointShadowDirection(direction);
}

inline float pointShadowAngularRadiusFromTexels(float radiusTexels,
                                                 std::uint32_t faceResolution) {
  const float safeRadius = std::isfinite(radiusTexels)
    ? std::clamp(radiusTexels, 0.0F, 8.0F) : 1.5F;
  const float safeResolution = static_cast<float>(std::clamp(faceResolution, 1U, 16384U));
  // A cube face has a 90-degree field of view. Two divided by resolution
  // approximates the centre-texel angular footprint; offsets are applied in
  // direction space, not in a face's clamped UV rectangle.
  return std::atan((2.0F * safeRadius) / safeResolution);
}

struct PointShadowTangentFrame {
  glm::vec3 tangent{1.0F, 0.0F, 0.0F};
  glm::vec3 bitangent{0.0F, 1.0F, 0.0F};
};

inline PointShadowTangentFrame pointShadowTangentFrame(
    const glm::vec3& inputDirection) {
  const glm::vec3 direction = safePointShadowDirection(inputDirection);
  // Frisvad's orthonormal basis is continuous around the former Y-axis switch.
  // Its only singular direction is -Z, where an explicit finite frame is used.
  if (direction.z < -0.9999999F) {
    return {{0.0F, -1.0F, 0.0F}, {-1.0F, 0.0F, 0.0F}};
  }
  const float a = 1.0F / (1.0F + direction.z);
  const float b = -direction.x * direction.y * a;
  PointShadowTangentFrame frame;
  frame.tangent = glm::normalize(glm::vec3(
    1.0F - direction.x * direction.x * a, b, -direction.x));
  frame.bitangent = glm::normalize(glm::vec3(
    b, 1.0F - direction.y * direction.y * a, -direction.y));
  return frame;
}

inline glm::vec3 pointShadowOffsetDirection(const glm::vec3& inputDirection,
                                             const glm::vec2& poissonOffset,
                                             float angularRadiusRadians) {
  const glm::vec3 direction = safePointShadowDirection(inputDirection);
  const auto frame = pointShadowTangentFrame(direction);
  const glm::vec3 tangent = frame.tangent;
  const glm::vec3 bitangent = frame.bitangent;
  const glm::vec2 offset = {
    std::isfinite(poissonOffset.x) ? std::clamp(poissonOffset.x, -1.0F, 1.0F) : 0.0F,
    std::isfinite(poissonOffset.y) ? std::clamp(poissonOffset.y, -1.0F, 1.0F) : 0.0F
  };
  const float angle = std::isfinite(angularRadiusRadians)
    ? std::clamp(angularRadiusRadians, 0.0F, 0.35F) : 0.0F;
  const glm::vec3 tangentOffset = tangent * offset.x + bitangent * offset.y;
  return safePointShadowDirection(direction + tangentOffset * std::tan(angle));
}

inline float sanitizePointShadowFarPlane(float value) {
  return std::isfinite(value) ? std::clamp(value, 1.0F, 5000.0F) : 100.0F;
}

inline float encodePointShadowRadialDepth(float distance, float farPlane) {
  const float safeFarPlane = sanitizePointShadowFarPlane(farPlane);
  if (!std::isfinite(distance) || distance < 0.0F) return 1.0F;
  return std::clamp(distance / safeFarPlane, 0.0F, 1.0F);
}

inline bool pointShadowRadialDepthOccludes(float receiverDistance, float storedRadialDepth,
                                           float farPlane, float worldSpaceBias) {
  if (!std::isfinite(receiverDistance) || receiverDistance < 0.0F ||
      !std::isfinite(storedRadialDepth) || !std::isfinite(worldSpaceBias)) {
    return false;
  }
  const float safeFarPlane = sanitizePointShadowFarPlane(farPlane);
  const float receiverDepth = encodePointShadowRadialDepth(receiverDistance, safeFarPlane);
  const float storedDepth = std::clamp(storedRadialDepth, 0.0F, 1.0F);
  const float normalizedBias = std::clamp(worldSpaceBias, 0.0F, 0.5F) / safeFarPlane;
  return receiverDepth - normalizedBias > storedDepth;
}

inline PointShadowSettings sanitizePointShadowSettings(PointShadowSettings value) {
  if (value.resolution <= 512U) value.resolution = 512U;
  else if (value.resolution <= 1024U) value.resolution = 1024U;
  else value.resolution = 2048U;

  value.farPlane = sanitizePointShadowFarPlane(value.farPlane);
  const float maximumNearPlane = std::min(5.0F, value.farPlane * 0.25F);
  value.nearPlane = std::isfinite(value.nearPlane)
    ? std::clamp(value.nearPlane, 0.01F, maximumNearPlane) : 0.05F;
  value.depthBias = std::isfinite(value.depthBias)
    ? std::clamp(value.depthBias, 0.0F, 0.5F) : 0.02F;
  value.pcfRadiusTexels = std::isfinite(value.pcfRadiusTexels)
    ? std::clamp(value.pcfRadiusTexels, 0.0F, 8.0F) : 1.5F;
  value.pcfSamples = std::clamp(value.pcfSamples, 4U, 32U);
  return value;
}

} // namespace rage::render
