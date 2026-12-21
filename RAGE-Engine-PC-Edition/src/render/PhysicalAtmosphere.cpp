#include "render/PhysicalAtmosphere.hpp"

#include <algorithm>
#include <cmath>
#include <new>

namespace rage::render {
namespace {

constexpr float kPi = 3.14159265358979323846F;
constexpr float kRayleighBetaScale = 1.0e-6F;
const glm::vec3 kRayleighBeta{5.8F * kRayleighBetaScale,
                                  13.5F * kRayleighBetaScale,
                                  33.1F * kRayleighBetaScale};
const glm::vec3 kOzoneAbsorption{0.65e-6F, 1.88e-6F, 0.085e-6F};

struct DensitySample {
  float rayleigh{0.0F};
  float mie{0.0F};
  float ozone{0.0F};
};

struct OpticalDepth {
  float rayleigh{0.0F};
  float mie{0.0F};
  float ozone{0.0F};
};

bool finiteVector(const glm::vec3& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool validSettings(const PhysicalAtmosphereSettings& settings) {
  return settings.width >= 16U && settings.width <= 512U &&
    settings.height >= 8U && settings.height <= 256U &&
    settings.viewSamples >= 4U && settings.viewSamples <= 64U &&
    settings.sunSamples >= 2U && settings.sunSamples <= 32U &&
    std::isfinite(settings.planetRadiusMeters) && settings.planetRadiusMeters > 1000.0F &&
    std::isfinite(settings.atmosphereHeightMeters) && settings.atmosphereHeightMeters >= 1000.0F &&
    settings.atmosphereHeightMeters <= 250000.0F &&
    std::isfinite(settings.cameraAltitudeMeters) && settings.cameraAltitudeMeters >= 0.0F &&
    settings.cameraAltitudeMeters < settings.atmosphereHeightMeters &&
    std::isfinite(settings.rayleighScaleHeightMeters) && settings.rayleighScaleHeightMeters > 0.0F &&
    std::isfinite(settings.mieScaleHeightMeters) && settings.mieScaleHeightMeters > 0.0F &&
    std::isfinite(settings.ozoneCenterHeightMeters) && settings.ozoneCenterHeightMeters >= 0.0F &&
    std::isfinite(settings.ozoneHalfWidthMeters) && settings.ozoneHalfWidthMeters > 0.0F &&
    std::isfinite(settings.mieCoefficient) && settings.mieCoefficient >= 0.0F &&
    std::isfinite(settings.mieAnisotropy) && settings.mieAnisotropy >= -0.95F &&
    settings.mieAnisotropy <= 0.95F &&
    std::isfinite(settings.turbidity) && settings.turbidity >= 0.1F && settings.turbidity <= 20.0F &&
    std::isfinite(settings.sunAngularRadiusRadians) && settings.sunAngularRadiusRadians > 0.0F &&
    settings.sunAngularRadiusRadians < 0.1F &&
    finiteVector(settings.sunDirection) && glm::dot(settings.sunDirection, settings.sunDirection) > 1.0e-8F &&
    finiteVector(settings.solarRadiance) && glm::all(glm::greaterThanEqual(settings.solarRadiance, glm::vec3(0.0F))) &&
    finiteVector(settings.groundAlbedo) && glm::all(glm::greaterThanEqual(settings.groundAlbedo, glm::vec3(0.0F))) &&
    glm::all(glm::lessThanEqual(settings.groundAlbedo, glm::vec3(1.0F)));
}

DensitySample sampleDensity(float altitude, const PhysicalAtmosphereSettings& settings) {
  const float h = std::max(altitude, 0.0F);
  DensitySample density;
  density.rayleigh = std::exp(-h / settings.rayleighScaleHeightMeters);
  density.mie = std::exp(-h / settings.mieScaleHeightMeters);
  const float ozoneDistance = std::abs(h - settings.ozoneCenterHeightMeters);
  density.ozone = std::clamp(1.0F - ozoneDistance / settings.ozoneHalfWidthMeters, 0.0F, 1.0F);
  return density;
}

float raySphereExitDistance(const glm::vec3& origin, const glm::vec3& direction, float radius) {
  const float b = glm::dot(origin, direction);
  const float c = glm::dot(origin, origin) - radius * radius;
  const float discriminant = b * b - c;
  if (discriminant <= 0.0F) return 0.0F;
  const float exitDistance = -b + std::sqrt(discriminant);
  return std::max(exitDistance, 0.0F);
}

bool raySphereFirstHit(const glm::vec3& origin, const glm::vec3& direction,
                       float radius, float& distance) {
  const float b = glm::dot(origin, direction);
  const float c = glm::dot(origin, origin) - radius * radius;
  const float discriminant = b * b - c;
  if (discriminant < 0.0F) return false;
  const float candidate = -b - std::sqrt(discriminant);
  if (candidate <= 0.0F) return false;
  distance = candidate;
  return true;
}

OpticalDepth integrateOpticalDepth(const glm::vec3& origin, const glm::vec3& direction,
                                   float distance, std::uint32_t steps,
                                   const PhysicalAtmosphereSettings& settings) {
  OpticalDepth result;
  if (distance <= 0.0F || steps == 0U) return result;
  const float stepLength = distance / static_cast<float>(steps);
  const float planetRadius = settings.planetRadiusMeters;
  for (std::uint32_t i = 0; i < steps; ++i) {
    const glm::vec3 position = origin + direction * (stepLength * (static_cast<float>(i) + 0.5F));
    const float altitude = std::max(glm::length(position) - planetRadius, 0.0F);
    const DensitySample density = sampleDensity(altitude, settings);
    result.rayleigh += density.rayleigh * stepLength;
    result.mie += density.mie * stepLength;
    result.ozone += density.ozone * stepLength;
  }
  return result;
}

glm::vec3 transmittance(const OpticalDepth& depth, const PhysicalAtmosphereSettings& settings) {
  const glm::vec3 mieExtinction(settings.mieCoefficient * settings.turbidity * 1.1F);
  const glm::vec3 opticalDepthRgb = kRayleighBeta * depth.rayleigh +
    mieExtinction * depth.mie + kOzoneAbsorption * depth.ozone;
  return glm::exp(-glm::max(opticalDepthRgb, glm::vec3(0.0F)));
}

glm::vec3 directionFromEquirectangular(float u, float v) {
  const float theta = v * kPi;
  const float phi = (u - 0.5F) * 2.0F * kPi;
  const float sinTheta = std::sin(theta);
  return glm::normalize(glm::vec3(sinTheta * std::cos(phi),
                                  std::cos(theta),
                                  sinTheta * std::sin(phi)));
}

} // namespace

glm::vec3 evaluatePhysicalAtmosphereSky(glm::vec3 direction,
                                        const PhysicalAtmosphereSettings& settings) {
  if (!validSettings(settings) || !finiteVector(direction)) return glm::vec3(0.0F);
  const float directionLengthSquared = glm::dot(direction, direction);
  if (directionLengthSquared < 1.0e-8F) return glm::vec3(0.0F);
  direction *= glm::inversesqrt(directionLengthSquared);

  const glm::vec3 sunDirection = glm::normalize(settings.sunDirection);
  const float planetRadius = settings.planetRadiusMeters;
  const float atmosphereRadius = planetRadius + settings.atmosphereHeightMeters;
  const glm::vec3 origin{0.0F, planetRadius + settings.cameraAltitudeMeters, 0.0F};

  const float atmosphereExit = raySphereExitDistance(origin, direction, atmosphereRadius);
  if (atmosphereExit <= 0.0F) return glm::vec3(0.0F);

  float groundDistance = 0.0F;
  const bool hitsGround = raySphereFirstHit(origin, direction, planetRadius, groundDistance);
  const float viewDistance = hitsGround ? std::min(groundDistance, atmosphereExit) : atmosphereExit;

  const float g = settings.mieAnisotropy;
  const float mu = std::clamp(glm::dot(direction, sunDirection), -1.0F, 1.0F);
  const float rayleighPhase = (3.0F / (16.0F * kPi)) * (1.0F + mu * mu);
  const float mieDenominator = std::max(1.0F + g * g - 2.0F * g * mu, 1.0e-3F);
  const float miePhase = (1.0F - g * g) /
    (4.0F * kPi * mieDenominator * std::sqrt(mieDenominator));

  const float viewStepLength = viewDistance / static_cast<float>(settings.viewSamples);
  OpticalDepth viewDepth;
  glm::vec3 radiance(0.0F);
  const glm::vec3 mieScattering(settings.mieCoefficient * settings.turbidity);

  for (std::uint32_t i = 0; i < settings.viewSamples; ++i) {
    const glm::vec3 samplePosition = origin +
      direction * (viewStepLength * (static_cast<float>(i) + 0.5F));
    const float altitude = std::max(glm::length(samplePosition) - planetRadius, 0.0F);
    const DensitySample density = sampleDensity(altitude, settings);

    const glm::vec3 radial = glm::normalize(samplePosition);
    // A point on the night side of the planet cannot see the sun.
    if (glm::dot(radial, sunDirection) <= 0.0F) {
      viewDepth.rayleigh += density.rayleigh * viewStepLength;
      viewDepth.mie += density.mie * viewStepLength;
      viewDepth.ozone += density.ozone * viewStepLength;
      continue;
    }

    const float sunDistance = raySphereExitDistance(samplePosition, sunDirection, atmosphereRadius);
    const OpticalDepth sunDepth = integrateOpticalDepth(
      samplePosition, sunDirection, sunDistance, settings.sunSamples, settings);
    const glm::vec3 sunTransmission = transmittance(sunDepth, settings);
    const glm::vec3 viewTransmission = transmittance(viewDepth, settings);

    const glm::vec3 rayleighScatter = kRayleighBeta * density.rayleigh * rayleighPhase;
    const glm::vec3 mieScatter = mieScattering * density.mie * miePhase;
    radiance += viewTransmission * sunTransmission *
      (rayleighScatter + mieScatter) * settings.solarRadiance * viewStepLength;

    viewDepth.rayleigh += density.rayleigh * viewStepLength;
    viewDepth.mie += density.mie * viewStepLength;
    viewDepth.ozone += density.ozone * viewStepLength;
  }

  if (hitsGround && groundDistance <= atmosphereExit) {
    const glm::vec3 hitPosition = origin + direction * groundDistance;
    const glm::vec3 groundNormal = glm::normalize(hitPosition);
    const float sunCosine = std::max(glm::dot(groundNormal, sunDirection), 0.0F);
    // A low-energy Lambertian ground term prevents the lower hemisphere from
    // becoming an artificial black void when the sky is used as an environment.
    radiance += settings.groundAlbedo * (0.025F + 0.12F * sunCosine);
  } else {
    const float sunCosine = glm::dot(direction, sunDirection);
    if (sunCosine >= std::cos(settings.sunAngularRadiusRadians)) {
      radiance += settings.solarRadiance * transmittance(viewDepth, settings);
    }
  }

  if (!finiteVector(radiance)) return glm::vec3(0.0F);
  return glm::max(radiance, glm::vec3(0.0F));
}

bool generatePhysicalAtmosphereSky(RadianceHdrImage& output,
                                   const PhysicalAtmosphereSettings& settings,
                                   std::string* error) {
  output = {};
  if (!validSettings(settings)) {
    if (error) *error = "Physical atmosphere settings are invalid or outside the supported limits.";
    return false;
  }

  try {
    output.width = settings.width;
    output.height = settings.height;
    output.pixels.resize(static_cast<std::size_t>(settings.width) * settings.height);
    for (std::uint32_t y = 0; y < settings.height; ++y) {
      for (std::uint32_t x = 0; x < settings.width; ++x) {
        const float u = (static_cast<float>(x) + 0.5F) / static_cast<float>(settings.width);
        const float v = (static_cast<float>(y) + 0.5F) / static_cast<float>(settings.height);
        const glm::vec3 direction = directionFromEquirectangular(u, v);
        output.pixels[static_cast<std::size_t>(y) * settings.width + x] =
          evaluatePhysicalAtmosphereSky(direction, settings);
      }
    }
  } catch (const std::bad_alloc&) {
    output = {};
    if (error) *error = "Not enough memory to generate the physical atmosphere environment.";
    return false;
  }

  return true;
}

} // namespace rage::render
