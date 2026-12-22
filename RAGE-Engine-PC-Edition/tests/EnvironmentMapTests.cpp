#include "render/EnvironmentMap.hpp"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}

bool near(float a, float b, float tolerance = 0.03F) {
  return std::abs(a - b) <= tolerance;
}

} // namespace

int main() {
  const auto performance = rage::render::iblSettingsForQuality(
    rage::render::IblQualityPreset::Performance);
  const auto balanced = rage::render::iblSettingsForQuality(
    rage::render::IblQualityPreset::Balanced);
  const auto high = rage::render::iblSettingsForQuality(
    rage::render::IblQualityPreset::High);
  const auto invalidQuality = rage::render::iblSettingsForQuality(
    static_cast<rage::render::IblQualityPreset>(255U));
  require(performance.environmentSize == 64U &&
          performance.prefilteredSize == 64U &&
          performance.sampleCount == 32U,
          "Performance IBL preset must use the bounded low-cost profile.");
  require(balanced.environmentSize == 128U &&
          balanced.irradianceSize == 16U &&
          balanced.prefilteredSize == 128U &&
          balanced.sampleCount == 64U,
          "Balanced IBL preset must preserve the existing renderer defaults.");
  require(high.environmentSize == 256U &&
          high.irradianceSize == 32U &&
          high.prefilteredSize == 256U &&
          high.sampleCount == 128U,
          "High IBL preset must increase environment resolution and convolution samples.");
  require(invalidQuality.environmentSize == balanced.environmentSize &&
          invalidQuality.sampleCount == balanced.sampleCount,
          "Unknown IBL quality values must safely fall back to Balanced.");

  const auto path = std::filesystem::temp_directory_path() / "rage_test_environment.hdr";
  {
    std::ofstream file(path, std::ios::binary);
    require(file.is_open(), "Could not create synthetic Radiance HDR file.");
    file << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 4\n";
    // RGBE (128, 64, 32, 129) represents linear RGB approximately (1, 0.5, 0.25).
    const unsigned char pixel[4]{128, 64, 32, 129};
    for (int i = 0; i < 8; ++i) {
      file.write(reinterpret_cast<const char*>(pixel), 4);
    }
  }

  rage::render::RadianceHdrImage image;
  std::string error;
  require(rage::render::loadRadianceHdr(path, image, &error),
          "Synthetic Radiance HDR decode failed: " + error);
  require(image.width == 4 && image.height == 2, "Decoded HDR dimensions should match the file.");
  const glm::vec3 sample = image.sample(glm::vec3(1.0F, 0.0F, 0.0F));
  require(near(sample.x, 1.0F) && near(sample.y, 0.5F) && near(sample.z, 0.25F),
          "RGBE bytes should decode into linear radiance values.");

  rage::render::IblGenerationSettings settings;
  settings.environmentSize = 8;
  settings.irradianceSize = 4;
  settings.prefilteredSize = 8;
  settings.prefilteredMipLevels = 4;
  settings.brdfSize = 8;
  settings.sampleCount = 16;

  rage::render::IblCpuMaps maps;
  require(rage::render::generateIblCpuMaps(image, maps, settings, &error),
          "CPU IBL generation failed: " + error);
  require(maps.environmentFaces.size() == 8U * 8U * 6U,
          "Environment cubemap should contain six faces.");
  require(maps.irradianceFaces.size() == 4U * 4U * 6U,
          "Diffuse irradiance cubemap should contain six faces.");
  require(maps.prefilteredMipLevels == 4U && maps.prefilteredFaces.size() > maps.environmentFaces.size(),
          "Prefiltered environment should contain the requested mip chain.");
  require(maps.brdfLut.size() == 8U * 8U, "BRDF integration LUT dimensions should match settings.");
  for (const auto& pixel : maps.prefilteredFaces) {
    require(std::isfinite(pixel.r) && std::isfinite(pixel.g) && std::isfinite(pixel.b),
            "Prefiltered environment must not contain NaN or infinity.");
  }
  for (const auto& pixel : maps.brdfLut) {
    require(std::isfinite(pixel.r) && std::isfinite(pixel.g) &&
            pixel.r >= 0.0F && pixel.g >= 0.0F,
            "BRDF LUT values must be finite and non-negative.");
  }

  rage::render::RadianceHdrImage invalid;
  require(!rage::render::loadRadianceHdr(path.string() + ".missing", invalid, &error),
          "Missing HDR files must return a clean error.");
  std::filesystem::remove(path);
  std::cout << "PASS: Radiance HDR decoding and CPU IBL generation\n";
  return 0;
}
