#include "render/ScreenSpaceSettings.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

int main() {
  rage::render::ScreenSpaceSettings settings;
  settings.reflectionMaxDistance = 5000.0F;
  settings.reflectionThickness = -10.0F;
  settings.indirectRadiusPixels = std::numeric_limits<float>::quiet_NaN();
  settings.reflectionStrength = 99.0F;
  settings.indirectStrength = -1.0F;
  settings.indirectHistoryWeight = 2.0F;
  const auto safe = rage::render::sanitizeScreenSpaceSettings(settings);

  if (safe.reflectionMaxDistance != 200.0F ||
      safe.reflectionThickness != 0.01F ||
      safe.indirectRadiusPixels != 48.0F ||
      safe.reflectionStrength != 2.0F ||
      safe.indirectStrength != 0.0F ||
      safe.indirectHistoryWeight != 0.95F ||
      !safe.reflectionsEnabled || !safe.indirectLightingEnabled) {
    std::cerr << "FAIL: screen-space settings were not safely clamped.\n";
    return EXIT_FAILURE;
  }

  std::cout << "PASS: screen-space effect settings validation\n";
  return EXIT_SUCCESS;
}
