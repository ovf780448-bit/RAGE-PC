#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace rage::render {

struct RadianceHdrImage {
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::vector<glm::vec3> pixels;

  [[nodiscard]] glm::vec3 sample(glm::vec3 direction) const;
};

enum class IblQualityPreset : std::uint8_t {
  Performance = 0,
  Balanced = 1,
  High = 2
};

[[nodiscard]] inline IblQualityPreset sanitizeIblQualityPreset(
    IblQualityPreset quality) noexcept {
  switch (quality) {
    case IblQualityPreset::Performance:
    case IblQualityPreset::Balanced:
    case IblQualityPreset::High:
      return quality;
    default:
      return IblQualityPreset::Balanced;
  }
}

struct IblGenerationSettings {
  std::uint32_t environmentSize{128};
  std::uint32_t irradianceSize{16};
  std::uint32_t prefilteredSize{128};
  std::uint32_t prefilteredMipLevels{8};
  std::uint32_t brdfSize{64};
  std::uint32_t sampleCount{64};
};

[[nodiscard]] IblGenerationSettings iblSettingsForQuality(
  IblQualityPreset quality) noexcept;

struct IblCpuMaps {
  std::uint32_t environmentSize{0};
  std::uint32_t irradianceSize{0};
  std::uint32_t prefilteredSize{0};
  std::uint32_t prefilteredMipLevels{0};
  std::uint32_t brdfSize{0};

  // Cubemap data is laid out as mip level, then face (+X, -X, +Y, -Y, +Z, -Z),
  // then rows and columns. Environment/irradiance maps have one mip level.
  std::vector<glm::vec4> environmentFaces;
  std::vector<glm::vec4> irradianceFaces;
  std::vector<glm::vec4> prefilteredFaces;
  std::vector<glm::vec4> brdfLut;
};

[[nodiscard]] bool loadRadianceHdr(const std::filesystem::path& path,
                                   RadianceHdrImage& image,
                                   std::string* error = nullptr);

[[nodiscard]] bool generateIblCpuMaps(const RadianceHdrImage& source,
                                      IblCpuMaps& output,
                                      const IblGenerationSettings& settings = {},
                                      std::string* error = nullptr);

} // namespace rage::render
