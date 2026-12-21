#include "render/PhysicalAtmosphere.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}

bool finiteColor(const glm::vec3& value) {
  return std::isfinite(value.r) && std::isfinite(value.g) && std::isfinite(value.b);
}

} // namespace

int main() {
  rage::render::PhysicalAtmosphereSettings settings;
  settings.width = 64;
  settings.height = 32;
  settings.viewSamples = 16;
  settings.sunSamples = 6;
  settings.sunDirection = glm::normalize(glm::vec3(1.0F, 0.65F, 0.15F));

  rage::render::RadianceHdrImage sky;
  std::string error;
  require(rage::render::generatePhysicalAtmosphereSky(sky, settings, &error),
          "Physical atmosphere generation failed: " + error);
  require(sky.width == settings.width && sky.height == settings.height,
          "Generated atmosphere dimensions do not match settings.");
  require(sky.pixels.size() == static_cast<std::size_t>(settings.width) * settings.height,
          "Generated atmosphere pixel count is incorrect.");

  const glm::vec3 zenith = rage::render::evaluatePhysicalAtmosphereSky({0.0F, 1.0F, 0.0F}, settings);
  const glm::vec3 horizon = rage::render::evaluatePhysicalAtmosphereSky({1.0F, 0.025F, 0.0F}, settings);
  const glm::vec3 sun = rage::render::evaluatePhysicalAtmosphereSky(settings.sunDirection, settings);
  const glm::vec3 antiSun = rage::render::evaluatePhysicalAtmosphereSky(-settings.sunDirection, settings);

  require(finiteColor(zenith) && finiteColor(horizon) && finiteColor(sun) && finiteColor(antiSun),
          "Atmosphere evaluation must never produce NaN or infinity.");
  require(zenith.b > zenith.r,
          "Rayleigh scattering should make the daytime zenith blue-weighted.");
  require(glm::length(sun) > glm::length(antiSun),
          "The solar direction should be brighter than the opposite direction.");
  for (const auto& pixel : sky.pixels) {
    require(finiteColor(pixel) && glm::all(glm::greaterThanEqual(pixel, glm::vec3(0.0F))),
            "Generated HDR pixels must be finite and non-negative.");
  }

  auto invalid = settings;
  invalid.width = 0;
  require(!rage::render::generatePhysicalAtmosphereSky(sky, invalid, &error),
          "Zero-sized atmosphere maps must be rejected.");
  require(sky.width == 0 && sky.height == 0 && sky.pixels.empty(),
          "Failed generation must leave an empty output.");

  std::cout << "PASS: physical atmosphere single-scattering environment generation\n";
  return 0;
}
