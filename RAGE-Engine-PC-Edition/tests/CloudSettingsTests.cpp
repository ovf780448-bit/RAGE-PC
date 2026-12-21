#include "render/CloudSettings.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

int main() {
  using namespace rage::render;
  VolumetricCloudSettings settings{};
  settings.coverage = 4.0F;
  settings.density = -2.0F;
  settings.windDirection = {0.0F, 0.0F};
  settings.quality = CloudQuality::Ultra;
  const auto safe = sanitizeCloudSettings(settings);
  assert(safe.coverage == 1.0F);
  assert(safe.density == 0.05F);
  assert(std::abs(glm::length(safe.windDirection) - 1.0F) < 1.0e-5F);
  assert(safe.viewSteps == 48U && safe.lightSteps == 4U);

  settings.coverage = std::numeric_limits<float>::quiet_NaN();
  settings.baseAltitude = std::numeric_limits<float>::infinity();
  settings.quality = static_cast<CloudQuality>(999U);
  const auto repaired = sanitizeCloudSettings(settings);
  assert(std::abs(repaired.coverage - 0.56F) < 1.0e-5F);
  assert(std::abs(repaired.baseAltitude - 34.0F) < 1.0e-5F);
  assert(repaired.quality == CloudQuality::High);
  assert(repaired.viewSteps == 32U && repaired.lightSteps == 3U);

  std::cout << "Volumetric cloud settings tests passed.\n";
  return 0;
}
