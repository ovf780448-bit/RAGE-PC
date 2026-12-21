#pragma once

#include <algorithm>
#include <cmath>

namespace rage::render {

struct ScreenSpaceSettings {
  bool reflectionsEnabled{true};
  bool indirectLightingEnabled{true};
  float reflectionMaxDistance{80.0F};
  float reflectionThickness{0.14F};
  float indirectRadiusPixels{48.0F};
  float reflectionStrength{1.0F};
  float indirectStrength{0.45F};
  float indirectHistoryWeight{0.88F};
};

[[nodiscard]] inline ScreenSpaceSettings sanitizeScreenSpaceSettings(
    ScreenSpaceSettings settings) {
  const auto finiteOr = [](float value, float fallback) {
    return std::isfinite(value) ? value : fallback;
  };
  settings.reflectionMaxDistance = std::clamp(
    finiteOr(settings.reflectionMaxDistance, 80.0F), 2.0F, 200.0F);
  settings.reflectionThickness = std::clamp(
    finiteOr(settings.reflectionThickness, 0.14F), 0.01F, 1.0F);
  settings.indirectRadiusPixels = std::clamp(
    finiteOr(settings.indirectRadiusPixels, 48.0F), 8.0F, 128.0F);
  settings.reflectionStrength = std::clamp(
    finiteOr(settings.reflectionStrength, 1.0F), 0.0F, 2.0F);
  settings.indirectStrength = std::clamp(
    finiteOr(settings.indirectStrength, 0.45F), 0.0F, 2.0F);
  settings.indirectHistoryWeight = std::clamp(
    finiteOr(settings.indirectHistoryWeight, 0.88F), 0.0F, 0.95F);
  return settings;
}

} // namespace rage::render
