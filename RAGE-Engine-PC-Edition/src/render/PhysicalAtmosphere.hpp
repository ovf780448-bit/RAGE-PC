#pragma once

#include "render/EnvironmentMap.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>

namespace rage::render {

// Parameters for a single-scattering planetary atmosphere. Distances are metres;
// radiometric scale is HDR-relative and is calibrated for the engine's ACES path.
struct PhysicalAtmosphereSettings {
  std::uint32_t width{128};
  std::uint32_t height{64};
  std::uint32_t viewSamples{24};
  std::uint32_t sunSamples{8};
  float planetRadiusMeters{6360000.0F};
  float atmosphereHeightMeters{80000.0F};
  float cameraAltitudeMeters{2.0F};
  float rayleighScaleHeightMeters{8000.0F};
  float mieScaleHeightMeters{1200.0F};
  float ozoneCenterHeightMeters{25000.0F};
  float ozoneHalfWidthMeters{15000.0F};
  float mieCoefficient{2.0e-5F};
  float mieAnisotropy{0.76F};
  float turbidity{2.0F};
  float sunAngularRadiusRadians{0.004675F};
  glm::vec3 sunDirection{0.45F, 0.80F, 0.38F};
  glm::vec3 solarRadiance{45.0F, 43.0F, 38.0F};
  glm::vec3 groundAlbedo{0.16F, 0.18F, 0.13F};
};

[[nodiscard]] glm::vec3 evaluatePhysicalAtmosphereSky(
    glm::vec3 direction,
    const PhysicalAtmosphereSettings& settings = {});

[[nodiscard]] bool generatePhysicalAtmosphereSky(
    RadianceHdrImage& output,
    const PhysicalAtmosphereSettings& settings = {},
    std::string* error = nullptr);

} // namespace rage::render
