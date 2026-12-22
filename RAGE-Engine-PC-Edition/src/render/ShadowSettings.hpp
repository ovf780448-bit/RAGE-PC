#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include <glm/glm.hpp>

namespace rage::render {

enum class ShadowQualityPreset : std::uint32_t {
  Low = 0, Medium = 1, High = 2, Ultra = 3, Custom = 4
};

enum class ShadowFilter : std::uint32_t {
  Hard = 0, PCF = 1, PCSS = 2
};

struct ShadowSettings {
  float maxDistance{300.0F};
  float splitLambda{0.65F};
  float cascadeBlend{0.10F};
  float depthBias{0.0007F};
  float normalBias{0.35F};
  ShadowQualityPreset qualityPreset{ShadowQualityPreset::High};
  ShadowFilter filter{ShadowFilter::PCF};
  std::uint32_t customResolution{4096U};
  std::uint32_t pcfRadius{2U};
  std::uint32_t localPcfRadius{1U};
  float pcssLightSize{4.0F}; // Search/filter radius in shadow-map texels.
  std::uint32_t pcssBlockerSamples{16U};
  std::uint32_t pcssFilterSamples{16U};
  bool debugCascadeColors{false};
};

inline float sanitizeShadowDistance(float value) {
  return std::isfinite(value) ? std::clamp(value, 25.0F, 5000.0F) : 300.0F;
}

inline float sanitizeShadowSplitLambda(float value) {
  return std::isfinite(value) ? std::clamp(value, 0.0F, 1.0F) : 0.65F;
}

inline float sanitizeShadowCascadeBlend(float value) {
  return std::isfinite(value) ? std::clamp(value, 0.0F, 0.25F) : 0.10F;
}

inline float sanitizeShadowDepthBias(float value) {
  return std::isfinite(value) ? std::clamp(value, 0.00001F, 0.01F) : 0.0007F;
}

inline float sanitizeShadowNormalBias(float value) {
  return std::isfinite(value) ? std::clamp(value, 0.0F, 2.0F) : 0.35F;
}

inline std::uint32_t sanitizeLocalShadowPcfRadius(std::uint32_t value) {
  return std::clamp(value, 0U, 2U);
}

inline ShadowQualityPreset sanitizeShadowQualityPreset(ShadowQualityPreset value) {
  const auto raw = static_cast<std::uint32_t>(value);
  return raw <= static_cast<std::uint32_t>(ShadowQualityPreset::Custom)
    ? value : ShadowQualityPreset::High;
}

inline ShadowFilter sanitizeShadowFilter(ShadowFilter value) {
  const auto raw = static_cast<std::uint32_t>(value);
  return raw <= static_cast<std::uint32_t>(ShadowFilter::PCSS)
    ? value : ShadowFilter::PCF;
}

inline std::uint32_t sanitizeShadowResolution(std::uint32_t value) {
  if (value <= 1024U) return 1024U;
  if (value <= 2048U) return 2048U;
  return 4096U;
}

inline std::uint32_t shadowResolutionForQuality(const ShadowSettings& settings) {
  switch (sanitizeShadowQualityPreset(settings.qualityPreset)) {
    case ShadowQualityPreset::Low: return 1024U;
    case ShadowQualityPreset::Medium: return 2048U;
    case ShadowQualityPreset::High:
    case ShadowQualityPreset::Ultra: return 4096U;
    case ShadowQualityPreset::Custom: return sanitizeShadowResolution(settings.customResolution);
  }
  return 4096U;
}

inline void applyShadowQualityPreset(ShadowSettings& settings, ShadowQualityPreset preset) {
  settings.qualityPreset = sanitizeShadowQualityPreset(preset);
  switch (settings.qualityPreset) {
    case ShadowQualityPreset::Low:
      settings.customResolution = 1024U;
      settings.filter = ShadowFilter::PCF;
      settings.pcfRadius = 1U;
      settings.localPcfRadius = 0U;
      settings.pcssBlockerSamples = 8U;
      settings.pcssFilterSamples = 8U;
      break;
    case ShadowQualityPreset::Medium:
      settings.customResolution = 2048U;
      settings.filter = ShadowFilter::PCF;
      settings.pcfRadius = 2U;
      settings.localPcfRadius = 1U;
      settings.pcssBlockerSamples = 8U;
      settings.pcssFilterSamples = 16U;
      break;
    case ShadowQualityPreset::High:
      settings.customResolution = 4096U;
      settings.filter = ShadowFilter::PCF;
      settings.pcfRadius = 2U;
      settings.localPcfRadius = 1U;
      settings.pcssBlockerSamples = 16U;
      settings.pcssFilterSamples = 16U;
      break;
    case ShadowQualityPreset::Ultra:
      settings.customResolution = 4096U;
      settings.filter = ShadowFilter::PCSS;
      settings.pcfRadius = 3U;
      settings.localPcfRadius = 2U;
      settings.pcssBlockerSamples = 24U;
      settings.pcssFilterSamples = 32U;
      break;
    case ShadowQualityPreset::Custom:
      settings.customResolution = sanitizeShadowResolution(settings.customResolution);
      break;
  }
}

inline ShadowSettings sanitizeShadowSettings(ShadowSettings value) {
  value.maxDistance = sanitizeShadowDistance(value.maxDistance);
  value.splitLambda = sanitizeShadowSplitLambda(value.splitLambda);
  value.cascadeBlend = sanitizeShadowCascadeBlend(value.cascadeBlend);
  value.depthBias = sanitizeShadowDepthBias(value.depthBias);
  value.normalBias = sanitizeShadowNormalBias(value.normalBias);
  value.qualityPreset = sanitizeShadowQualityPreset(value.qualityPreset);
  value.filter = sanitizeShadowFilter(value.filter);
  value.customResolution = sanitizeShadowResolution(value.customResolution);
  value.pcfRadius = std::clamp(value.pcfRadius, 0U, 3U);
  value.localPcfRadius = sanitizeLocalShadowPcfRadius(value.localPcfRadius);
  value.pcssLightSize = std::isfinite(value.pcssLightSize)
    ? std::clamp(value.pcssLightSize, 0.5F, 16.0F) : 4.0F;
  value.pcssBlockerSamples = std::clamp(value.pcssBlockerSamples, 4U, 32U);
  value.pcssFilterSamples = std::clamp(value.pcssFilterSamples, 4U, 32U);
  return value;
}

inline glm::vec4 calculateShadowCascadeSplits(float nearPlane, float farPlane,
                                               float splitLambda) {
  nearPlane = std::isfinite(nearPlane) ? std::max(nearPlane, 0.001F) : 0.1F;
  farPlane = std::isfinite(farPlane) ? std::max(farPlane, nearPlane + 1.0F) : 300.0F;
  splitLambda = sanitizeShadowSplitLambda(splitLambda);
  glm::vec4 result{0.0F};
  for (std::uint32_t cascade = 0; cascade < 4; ++cascade) {
    const float fraction = static_cast<float>(cascade + 1U) / 4.0F;
    const float logarithmic = nearPlane * std::pow(farPlane / nearPlane, fraction);
    const float uniform = nearPlane + (farPlane - nearPlane) * fraction;
    result[static_cast<glm::length_t>(cascade)] =
      splitLambda * logarithmic + (1.0F - splitLambda) * uniform;
  }
  result.w = farPlane;
  return result;
}

inline float calculateShadowCascadeNearPlane(std::uint32_t cascade,
                                              const glm::vec4& splits,
                                              float nearPlane, float cascadeBlend) {
  nearPlane = std::isfinite(nearPlane) ? std::max(nearPlane, 0.001F) : 0.1F;
  if (cascade == 0U) return nearPlane;
  if (cascade > 3U) cascade = 3U;
  const float previous = splits[static_cast<glm::length_t>(cascade - 1U)];
  const float beforePrevious = cascade == 1U
    ? nearPlane : splits[static_cast<glm::length_t>(cascade - 2U)];
  const float interval = std::max(previous - beforePrevious, 0.0F);
  return std::max(nearPlane,
                  previous - interval * sanitizeShadowCascadeBlend(cascadeBlend));
}

} // namespace rage::render
