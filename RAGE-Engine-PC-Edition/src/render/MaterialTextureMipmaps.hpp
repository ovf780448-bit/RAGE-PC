#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace rage::render {

enum class MaterialMipSemantic : std::uint8_t {
  SrgbColor = 0,
  LinearData = 1,
  NormalMap = 2,
  MetallicRoughness = 3
};

struct Rgba8MipLevel {
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::size_t byteOffset{0};
  std::size_t byteSize{0};
};

struct Rgba8MipChain {
  std::vector<std::uint8_t> pixels;
  std::vector<Rgba8MipLevel> levels;
};

[[nodiscard]] inline std::size_t rgba8MipLevelCount(std::uint32_t width,
                                                     std::uint32_t height) {
  if (width == 0U || height == 0U) return 0U;
  std::size_t count = 1U;
  while (width > 1U || height > 1U) {
    width = std::max(1U, width / 2U);
    height = std::max(1U, height / 2U);
    ++count;
  }
  return count;
}

[[nodiscard]] inline const std::array<float, 256>& srgbDecodeTable() {
  static const std::array<float, 256> table = [] {
    std::array<float, 256> values{};
    for (std::size_t index = 0; index < values.size(); ++index) {
      const float encoded = static_cast<float>(index) / 255.0F;
      values[index] = encoded <= 0.04045F
        ? encoded / 12.92F
        : std::pow((encoded + 0.055F) / 1.055F, 2.4F);
    }
    return values;
  }();
  return table;
}

[[nodiscard]] inline float srgbByteToLinear(std::uint8_t value) {
  return srgbDecodeTable()[value];
}

[[nodiscard]] inline std::uint8_t linearToSrgbByte(float value) {
  value = std::clamp(value, 0.0F, 1.0F);
  const float encoded = value <= 0.0031308F
    ? value * 12.92F
    : 1.055F * std::pow(value, 1.0F / 2.4F) - 0.055F;
  return static_cast<std::uint8_t>(std::clamp(
    std::lround(encoded * 255.0F), 0L, 255L));
}

namespace detail {

[[nodiscard]] inline bool buildRgba8MipChainFromBase(
    std::span<const std::uint8_t> basePixels,
    std::vector<std::uint8_t>* ownedBasePixels,
    std::uint32_t width,
    std::uint32_t height,
    MaterialMipSemantic semantic,
    Rgba8MipChain& output,
    std::string* error) {
  constexpr std::uint64_t kMaximumMipBytes = 512ULL * 1024ULL * 1024ULL;
  output = {};

  const auto fail = [error, &output](const char* message) {
    output = {};
    if (error) *error = message;
    return false;
  };

  if (width == 0U || height == 0U) return fail("Texture dimensions must be non-zero.");
  if (static_cast<std::uint32_t>(semantic) >
      static_cast<std::uint32_t>(MaterialMipSemantic::MetallicRoughness)) {
    return fail("Texture mip semantic is invalid.");
  }

  const std::uint64_t pixelCount = static_cast<std::uint64_t>(width) * height;
  if (pixelCount > kMaximumMipBytes / 4ULL) {
    return fail("Base texture exceeds the 512 MiB safety budget.");
  }
  const std::uint64_t baseBytes = pixelCount * 4ULL;
  if (baseBytes == 0ULL || baseBytes != basePixels.size()) {
    return fail("RGBA8 texture byte count does not match its dimensions.");
  }

  std::uint64_t totalBytes = baseBytes;
  std::uint32_t mipWidth = width;
  std::uint32_t mipHeight = height;
  while (mipWidth > 1U || mipHeight > 1U) {
    mipWidth = std::max(1U, mipWidth / 2U);
    mipHeight = std::max(1U, mipHeight / 2U);
    const std::uint64_t levelBytes =
      static_cast<std::uint64_t>(mipWidth) * mipHeight * 4ULL;
    if (levelBytes > kMaximumMipBytes - totalBytes) {
      return fail("Generated texture mip chain exceeds the 512 MiB safety budget.");
    }
    totalBytes += levelBytes;
  }

  if (totalBytes > std::numeric_limits<std::size_t>::max()) {
    return fail("Generated texture mip chain exceeds addressable memory.");
  }

  try {
    // The Vulkan import path transfers ownership of decoded pixels into this
    // chain, avoiding a second full-size copy of the base mip.
    if (ownedBasePixels != nullptr) {
      output.pixels = std::move(*ownedBasePixels);
    } else {
      output.pixels.assign(basePixels.begin(), basePixels.end());
    }
    output.pixels.reserve(static_cast<std::size_t>(totalBytes));
    output.levels.reserve(rgba8MipLevelCount(width, height));
    output.levels.push_back({width, height, 0U, static_cast<std::size_t>(baseBytes)});

    std::uint32_t sourceWidth = width;
    std::uint32_t sourceHeight = height;
    while (sourceWidth > 1U || sourceHeight > 1U) {
      const std::uint32_t destinationWidth = std::max(1U, sourceWidth / 2U);
      const std::uint32_t destinationHeight = std::max(1U, sourceHeight / 2U);
      const auto& sourceLevel = output.levels.back();
      const std::size_t destinationOffset = output.pixels.size();
      const std::size_t destinationBytes =
        static_cast<std::size_t>(destinationWidth) * destinationHeight * 4U;
      output.pixels.resize(destinationOffset + destinationBytes);

      for (std::uint32_t y = 0; y < destinationHeight; ++y) {
        const std::uint32_t yBegin = static_cast<std::uint32_t>(
          static_cast<std::uint64_t>(y) * sourceHeight / destinationHeight);
        const std::uint32_t yEnd = std::max(
          yBegin + 1U, static_cast<std::uint32_t>(
            static_cast<std::uint64_t>(y + 1U) * sourceHeight / destinationHeight));
        for (std::uint32_t x = 0; x < destinationWidth; ++x) {
          const std::uint32_t xBegin = static_cast<std::uint32_t>(
            static_cast<std::uint64_t>(x) * sourceWidth / destinationWidth);
          const std::uint32_t xEnd = std::max(
            xBegin + 1U, static_cast<std::uint32_t>(
              static_cast<std::uint64_t>(x + 1U) * sourceWidth / destinationWidth));

          float sum[4]{0.0F, 0.0F, 0.0F, 0.0F};
          std::uint32_t sampleCount = 0U;
          for (std::uint32_t sy = yBegin; sy < yEnd; ++sy) {
            for (std::uint32_t sx = xBegin; sx < xEnd; ++sx) {
              const std::size_t sourceIndex = sourceLevel.byteOffset +
                (static_cast<std::size_t>(sy) * sourceWidth + sx) * 4U;
              const auto* sample = output.pixels.data() + sourceIndex;
              if (semantic == MaterialMipSemantic::NormalMap) {
                sum[0] += static_cast<float>(sample[0]) / 127.5F - 1.0F;
                sum[1] += static_cast<float>(sample[1]) / 127.5F - 1.0F;
                sum[2] += static_cast<float>(sample[2]) / 127.5F - 1.0F;
              } else if (semantic == MaterialMipSemantic::SrgbColor) {
                sum[0] += srgbByteToLinear(sample[0]);
                sum[1] += srgbByteToLinear(sample[1]);
                sum[2] += srgbByteToLinear(sample[2]);
              } else {
                sum[0] += static_cast<float>(sample[0]) / 255.0F;
                if (semantic == MaterialMipSemantic::MetallicRoughness) {
                  const float roughness = static_cast<float>(sample[1]) / 255.0F;
                  sum[1] += roughness * roughness;
                } else {
                  sum[1] += static_cast<float>(sample[1]) / 255.0F;
                }
                sum[2] += static_cast<float>(sample[2]) / 255.0F;
              }
              sum[3] += static_cast<float>(sample[3]) / 255.0F;
              ++sampleCount;
            }
          }

          const float inverseCount = 1.0F / static_cast<float>(sampleCount);
          const std::size_t destinationIndex = destinationOffset +
            (static_cast<std::size_t>(y) * destinationWidth + x) * 4U;
          if (semantic == MaterialMipSemantic::NormalMap) {
            float nx = sum[0] * inverseCount;
            float ny = sum[1] * inverseCount;
            float nz = sum[2] * inverseCount;
            const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (length > 1.0e-6F) {
              nx /= length;
              ny /= length;
              nz /= length;
            } else {
              nx = 0.0F;
              ny = 0.0F;
              nz = 1.0F;
            }
            output.pixels[destinationIndex + 0U] = static_cast<std::uint8_t>(
              std::clamp(std::lround((nx * 0.5F + 0.5F) * 255.0F), 0L, 255L));
            output.pixels[destinationIndex + 1U] = static_cast<std::uint8_t>(
              std::clamp(std::lround((ny * 0.5F + 0.5F) * 255.0F), 0L, 255L));
            output.pixels[destinationIndex + 2U] = static_cast<std::uint8_t>(
              std::clamp(std::lround((nz * 0.5F + 0.5F) * 255.0F), 0L, 255L));
          } else {
            for (std::size_t channel = 0; channel < 3U; ++channel) {
              float average = sum[channel] * inverseCount;
              if (semantic == MaterialMipSemantic::MetallicRoughness && channel == 1U) {
                average = std::sqrt(std::max(average, 0.0F));
              }
              output.pixels[destinationIndex + channel] =
                semantic == MaterialMipSemantic::SrgbColor
                  ? linearToSrgbByte(average)
                  : static_cast<std::uint8_t>(std::clamp(
                      std::lround(average * 255.0F), 0L, 255L));
            }
          }
          output.pixels[destinationIndex + 3U] = static_cast<std::uint8_t>(
            std::clamp(std::lround(sum[3] * inverseCount * 255.0F), 0L, 255L));
        }
      }

      output.levels.push_back({
        destinationWidth, destinationHeight, destinationOffset, destinationBytes
      });
      sourceWidth = destinationWidth;
      sourceHeight = destinationHeight;
    }
  } catch (const std::bad_alloc&) {
    output = {};
    if (error) *error = "Not enough memory to generate the texture mip chain.";
    return false;
  }

  if (error) error->clear();
  return true;
}

} // namespace detail

[[nodiscard]] inline bool buildRgba8MipChain(
    std::span<const std::uint8_t> basePixels,
    std::uint32_t width,
    std::uint32_t height,
    MaterialMipSemantic semantic,
    Rgba8MipChain& output,
    std::string* error = nullptr) {
  return detail::buildRgba8MipChainFromBase(
    basePixels, nullptr, width, height, semantic, output, error);
}

[[nodiscard]] inline bool buildRgba8MipChain(
    std::vector<std::uint8_t>&& basePixels,
    std::uint32_t width,
    std::uint32_t height,
    MaterialMipSemantic semantic,
    Rgba8MipChain& output,
    std::string* error = nullptr) {
  const std::span<const std::uint8_t> baseView(basePixels);
  return detail::buildRgba8MipChainFromBase(
    baseView, &basePixels, width, height, semantic, output, error);
}

} // namespace rage::render
