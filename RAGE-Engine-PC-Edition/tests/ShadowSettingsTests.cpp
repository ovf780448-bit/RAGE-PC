#include "render/ShadowSettings.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
void require(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}
}

int main() {
  using namespace rage::render;
  const glm::vec4 uniform = calculateShadowCascadeSplits(0.1F, 400.0F, 0.0F);
  require(std::abs(uniform.x - 100.075F) < 0.01F &&
          std::abs(uniform.y - 200.05F) < 0.01F &&
          std::abs(uniform.z - 300.025F) < 0.01F &&
          std::abs(uniform.w - 400.0F) < 0.01F,
          "Lambda zero must produce four uniform cascade splits.");

  const glm::vec4 logarithmic = calculateShadowCascadeSplits(0.1F, 400.0F, 1.0F);
  require(logarithmic.x < uniform.x && logarithmic.y < uniform.y &&
          logarithmic.z < uniform.z,
          "Lambda one must concentrate more cascade range near the camera.");
  require(logarithmic.x > 0.1F && logarithmic.x < logarithmic.y &&
          logarithmic.y < logarithmic.z && logarithmic.z < logarithmic.w,
          "All four cascade splits must be finite and strictly increasing.");
  const float cascadeOneNear = calculateShadowCascadeNearPlane(1U, logarithmic, 0.1F, 0.1F);
  const float cascadeTwoNear = calculateShadowCascadeNearPlane(2U, logarithmic, 0.1F, 0.1F);
  require(cascadeOneNear < logarithmic.x && cascadeOneNear > 0.1F &&
          cascadeTwoNear < logarithmic.y && cascadeTwoNear > logarithmic.x,
          "Adjacent cascades must overlap so transition blending samples valid shadow maps.");
  require(calculateShadowCascadeNearPlane(1U, logarithmic, 0.1F, 0.0F) == logarithmic.x,
          "A zero blend width must not expand the next cascade.");

  require(sanitizeShadowDistance(std::numeric_limits<float>::quiet_NaN()) == 300.0F,
          "Non-finite shadow distance must use a safe default.");
  require(sanitizeShadowSplitLambda(2.0F) == 1.0F,
          "Split lambda must clamp to its supported range.");
  require(sanitizeShadowCascadeBlend(0.5F) == 0.25F,
          "Cascade blend must not exceed one quarter of an interval.");
  require(sanitizeShadowDepthBias(-1.0F) > 0.0F &&
          sanitizeShadowNormalBias(-1.0F) == 0.0F &&
          sanitizeShadowNormalBias(100.0F) == 2.0F,
          "Shadow depth and texel-scaled normal bias controls must be finite and bounded.");

  ShadowSettings preset{};
  applyShadowQualityPreset(preset, ShadowQualityPreset::Low);
  require(preset.localPcfRadius == 0U,
          "Low preset must minimize local-light shadow filtering.");
  require(shadowResolutionForQuality(preset) == 1024U,
          "Low preset must use a 1024 map per cascade.");
  applyShadowQualityPreset(preset, ShadowQualityPreset::Medium);
  require(preset.localPcfRadius == 1U,
          "Medium preset must use a balanced local shadow filter.");
  require(shadowResolutionForQuality(preset) == 2048U,
          "Medium preset must use a 2048 map per cascade.");
  applyShadowQualityPreset(preset, ShadowQualityPreset::Ultra);
  require(shadowResolutionForQuality(preset) == 4096U &&
          preset.filter == ShadowFilter::PCSS && preset.pcssFilterSamples == 32U,
          "Ultra preset must enable high-sample PCSS at 4096 resolution.");
  require(preset.localPcfRadius == 2U,
          "Ultra preset must use the maximum local shadow PCF radius.");
  preset.pcfRadius = 99U;
  preset.localPcfRadius = 99U;
  preset.pcssLightSize = std::numeric_limits<float>::infinity();
  preset.pcssBlockerSamples = 1U;
  preset = sanitizeShadowSettings(preset);
  require(preset.pcfRadius == 3U && preset.localPcfRadius == 2U &&
          preset.pcssLightSize == 4.0F && preset.pcssBlockerSamples == 4U,
          "Shadow filter controls must be clamped to safe ranges.");

  std::cout << "PASS: four-cascade shadow settings and split distribution\n";
  return 0;
}
