#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>

namespace rage::render {

enum class CloudQuality : std::uint32_t { Low = 0, Medium = 1, High = 2, Ultra = 3 };

struct VolumetricCloudSettings {
  bool enabled{true};
  CloudQuality quality{CloudQuality::High};
  float coverage{0.56F};
  float density{0.82F};
  float baseAltitude{34.0F};
  float thickness{42.0F};
  float windSpeed{1.8F};
  glm::vec2 windDirection{0.72F, 0.38F};
  float detailScale{1.0F};
  float silverLining{0.42F};
  float ambientMultiplier{1.0F};
  std::uint32_t viewSteps{40U};
  std::uint32_t lightSteps{4U};
};

[[nodiscard]] inline VolumetricCloudSettings sanitizeCloudSettings(VolumetricCloudSettings value) {
  const auto finiteOr = [](float v, float fallback) { return std::isfinite(v) ? v : fallback; };
  const auto rawQuality = static_cast<std::uint32_t>(value.quality);
  if (rawQuality > static_cast<std::uint32_t>(CloudQuality::Ultra)) value.quality = CloudQuality::High;
  value.coverage = std::clamp(finiteOr(value.coverage, 0.56F), 0.0F, 1.0F);
  value.density = std::clamp(finiteOr(value.density, 0.82F), 0.05F, 2.5F);
  value.baseAltitude = std::clamp(finiteOr(value.baseAltitude, 34.0F), 2.0F, 5000.0F);
  value.thickness = std::clamp(finiteOr(value.thickness, 42.0F), 4.0F, 2000.0F);
  value.windSpeed = std::clamp(finiteOr(value.windSpeed, 1.8F), 0.0F, 100.0F);
  if (!std::isfinite(value.windDirection.x) || !std::isfinite(value.windDirection.y) ||
      glm::dot(value.windDirection, value.windDirection) < 1.0e-6F) {
    value.windDirection = {0.72F, 0.38F};
  }
  value.windDirection = glm::normalize(value.windDirection);
  value.detailScale = std::clamp(finiteOr(value.detailScale, 1.0F), 0.2F, 4.0F);
  value.silverLining = std::clamp(finiteOr(value.silverLining, 0.42F), 0.0F, 2.0F);
  value.ambientMultiplier = std::clamp(finiteOr(value.ambientMultiplier, 1.0F), 0.0F, 3.0F);
  switch (value.quality) {
    case CloudQuality::Low:
      value.viewSteps = 12U; value.lightSteps = 1U; break;
    case CloudQuality::Medium:
      value.viewSteps = 20U; value.lightSteps = 2U; break;
    case CloudQuality::High:
      value.viewSteps = 32U; value.lightSteps = 3U; break;
    case CloudQuality::Ultra:
      value.viewSteps = 48U; value.lightSteps = 4U; break;
  }
  return value;
}

} // namespace rage::render
