#include "render/MaterialTextureMipmaps.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {
void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}
} // namespace

int main() {
  using namespace rage::render;

  require(rgba8MipLevelCount(4U, 2U) == 3U,
          "4x2 texture should have 4x2, 2x1 and 1x1 mip levels.");
  require(rgba8MipLevelCount(1U, 1U) == 1U,
          "A 1x1 fallback texture should keep a single mip level.");
  require(rgba8MipLevelCount(0U, 4U) == 0U,
          "Zero dimensions must not produce a mip chain.");

  const std::array<std::uint8_t, 8> blackWhite{{
    0U, 0U, 0U, 255U, 255U, 255U, 255U, 255U
  }};
  Rgba8MipChain srgb;
  std::string error;

  std::vector<std::uint8_t> ownedBase(blackWhite.begin(), blackWhite.end());
  Rgba8MipChain ownedMipChain;
  require(buildRgba8MipChain(std::move(ownedBase), 2U, 1U,
                             MaterialMipSemantic::SrgbColor, ownedMipChain, &error),
          "Owned-buffer mip generation failed: " + error);
  require(ownedBase.empty() && ownedMipChain.pixels.size() > blackWhite.size(),
          "The ownership overload must move the source buffer into the mip chain without copying.");
  require(buildRgba8MipChain(blackWhite, 2U, 1U,
                             MaterialMipSemantic::SrgbColor, srgb, &error),
          "sRGB mip generation failed: " + error);
  require(srgb.levels.size() == 2U && srgb.levels[1].width == 1U &&
          srgb.levels[1].height == 1U,
          "2x1 sRGB input should generate one 1x1 mip.");
  require(srgb.pixels[srgb.levels[1].byteOffset] >= 187U &&
          srgb.pixels[srgb.levels[1].byteOffset] <= 189U,
          "Black/white averaging must happen in linear light, producing about sRGB 188 rather than 128.");

  Rgba8MipChain linear;
  require(buildRgba8MipChain(blackWhite, 2U, 1U,
                             MaterialMipSemantic::LinearData, linear, &error),
          "Linear-data mip generation failed: " + error);
  require(linear.pixels[linear.levels[1].byteOffset] == 128U,
          "Linear data maps must be averaged directly without sRGB conversion.");

  const std::array<std::uint8_t, 8> metallicRoughnessInput{{
    0U, 0U, 0U, 255U,
    255U, 255U, 255U, 255U
  }};
  Rgba8MipChain metallicRoughness;
  require(buildRgba8MipChain(metallicRoughnessInput, 2U, 1U,
                             MaterialMipSemantic::MetallicRoughness,
                             metallicRoughness, &error),
          "Metallic/roughness mip generation failed: " + error);
  const auto mrOffset = metallicRoughness.levels[1].byteOffset;
  require(metallicRoughness.pixels[mrOffset] == 128U &&
          metallicRoughness.pixels[mrOffset + 2U] == 128U,
          "Metallic data must retain its linear arithmetic mean.");
  require(metallicRoughness.pixels[mrOffset + 1U] >= 179U &&
          metallicRoughness.pixels[mrOffset + 1U] <= 181U,
          "Roughness must use RMS filtering to preserve average microfacet variance.");

  const std::array<std::uint8_t, 8> twoNormals{{
    255U, 128U, 128U, 255U,
    128U, 128U, 255U, 255U
  }};
  Rgba8MipChain normals;
  require(buildRgba8MipChain(twoNormals, 2U, 1U,
                             MaterialMipSemantic::NormalMap, normals, &error),
          "Normal-map mip generation failed: " + error);
  const auto normalOffset = normals.levels[1].byteOffset;
  require(normals.pixels[normalOffset] >= 216U &&
          normals.pixels[normalOffset] <= 220U &&
          normals.pixels[normalOffset + 2U] >= 216U &&
          normals.pixels[normalOffset + 2U] <= 220U,
          "Averaged normal vectors must be renormalized before encoding.");

  const std::array<std::uint8_t, 12> oddWidth{{
    0U, 0U, 0U, 255U,
    90U, 90U, 90U, 255U,
    180U, 180U, 180U, 255U
  }};
  Rgba8MipChain odd;
  require(buildRgba8MipChain(oddWidth, 3U, 1U,
                             MaterialMipSemantic::LinearData, odd, &error),
          "Odd-width mip generation failed: " + error);
  require(odd.levels.size() == 2U &&
          odd.pixels[odd.levels[1].byteOffset] == 90U,
          "Odd-sized textures must include every source texel during downsampling.");

  Rgba8MipChain invalid;
  require(!buildRgba8MipChain(blackWhite, 0U, 1U,
                              MaterialMipSemantic::LinearData, invalid, &error),
          "Zero-width textures must be rejected.");
  require(!buildRgba8MipChain(blackWhite, 4U, 1U,
                              MaterialMipSemantic::LinearData, invalid, &error),
          "Mismatched RGBA byte counts must be rejected.");

  require(!buildRgba8MipChain(blackWhite, 2U, 1U,
                              static_cast<MaterialMipSemantic>(255U), invalid, &error),
          "Unknown texture semantics must be rejected.");
  require(!buildRgba8MipChain(blackWhite, 16384U, 16384U,
                              MaterialMipSemantic::LinearData, invalid, &error),
          "Oversized texture dimensions must be rejected before allocation.");
  require(srgbByteToLinear(128U) > 0.21F &&
          srgbByteToLinear(128U) < 0.22F,
          "The cached sRGB transfer table must produce the correct linear midpoint.");

  std::cout << "PASS: material mipmaps, sRGB, roughness variance and normal filtering\n";
  return 0;
}
