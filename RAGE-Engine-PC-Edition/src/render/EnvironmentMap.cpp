#include "render/EnvironmentMap.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <new>
#include <sstream>
#include <stdexcept>

namespace rage::render {
namespace {

constexpr float kPi = 3.14159265358979323846F;
constexpr float kTwoPi = 6.28318530717958647692F;

void setError(std::string* error, const std::string& message) {
  if (error) *error = message;
}

bool readExact(std::istream& stream, void* destination, std::size_t bytes) {
  stream.read(static_cast<char*>(destination), static_cast<std::streamsize>(bytes));
  return static_cast<std::size_t>(stream.gcount()) == bytes;
}

glm::vec3 rgbeToLinear(const std::array<std::uint8_t, 4>& rgbe) {
  if (rgbe[3] == 0U) return glm::vec3(0.0F);
  const float scale = std::ldexp(1.0F, static_cast<int>(rgbe[3]) - 136);
  return glm::vec3(static_cast<float>(rgbe[0]),
                   static_cast<float>(rgbe[1]),
                   static_cast<float>(rgbe[2])) * scale;
}

bool readRadianceScanline(std::istream& stream,
                          std::uint32_t width,
                          std::array<std::vector<std::uint8_t>, 4>& channels,
                          std::vector<std::array<std::uint8_t, 4>>& scanline,
                          std::array<std::uint8_t, 4>& oldPrevious,
                          std::uint32_t& oldRunRemaining,
                          std::uint32_t& oldRunShift) {
  std::array<std::uint8_t, 4> first{};
  if (!readExact(stream, first.data(), first.size())) return false;

  const bool modernRle = width >= 8U && width <= 32767U &&
    first[0] == 2U && first[1] == 2U && (first[2] & 0x80U) == 0U &&
    ((static_cast<std::uint32_t>(first[2]) << 8U) | first[3]) == width;

  if (modernRle) {
    for (auto& channel : channels) channel.resize(width);
    for (std::uint32_t component = 0; component < 4U; ++component) {
      std::uint32_t cursor = 0;
      while (cursor < width) {
        std::uint8_t code = 0;
        if (!readExact(stream, &code, 1)) return false;
        if (code > 128U) {
          const std::uint32_t runLength = static_cast<std::uint32_t>(code) - 128U;
          std::uint8_t value = 0;
          if (runLength == 0U || runLength > width - cursor ||
              !readExact(stream, &value, 1)) return false;
          std::fill_n(channels[component].begin() + cursor, runLength, value);
          cursor += runLength;
        } else {
          const std::uint32_t runLength = code;
          if (runLength == 0U || runLength > width - cursor ||
              !readExact(stream, channels[component].data() + cursor, runLength)) return false;
          cursor += runLength;
        }
      }
    }
    for (std::uint32_t x = 0; x < width; ++x) {
      scanline[x] = {channels[0][x], channels[1][x], channels[2][x], channels[3][x]};
    }
    oldRunRemaining = 0;
    oldRunShift = 0;
    oldPrevious = scanline.back();
    return true;
  }

  scanline[0] = first;
  oldPrevious = first;
  for (std::uint32_t x = 1; x < width; ++x) {
    if (oldRunRemaining > 0U) {
      scanline[x] = oldPrevious;
      --oldRunRemaining;
      continue;
    }

    std::array<std::uint8_t, 4> pixel{};
    if (!readExact(stream, pixel.data(), pixel.size())) return false;
    if (pixel[0] == 1U && pixel[1] == 1U && pixel[2] == 1U) {
      if (oldPrevious[3] == 0U || oldRunShift > 24U) return false;
      const std::uint64_t run = static_cast<std::uint64_t>(pixel[3]) << oldRunShift;
      if (run == 0U || run > static_cast<std::uint64_t>(width - x)) return false;
      oldRunRemaining = static_cast<std::uint32_t>(run);
      oldRunShift += 8U;
      scanline[x] = oldPrevious;
      --oldRunRemaining;
    } else {
      scanline[x] = pixel;
      oldPrevious = pixel;
      oldRunShift = 0;
    }
  }
  return true;
}

std::uint32_t reverseBits(std::uint32_t bits) {
  bits = (bits << 16U) | (bits >> 16U);
  bits = ((bits & 0x00ff00ffU) << 8U) | ((bits & 0xff00ff00U) >> 8U);
  bits = ((bits & 0x0f0f0f0fU) << 4U) | ((bits & 0xf0f0f0f0U) >> 4U);
  bits = ((bits & 0x33333333U) << 2U) | ((bits & 0xccccccccU) >> 2U);
  bits = ((bits & 0x55555555U) << 1U) | ((bits & 0xaaaaaaaaU) >> 1U);
  return bits;
}

glm::vec2 hammersley(std::uint32_t index, std::uint32_t count) {
  return {static_cast<float>(index) / static_cast<float>(count),
          static_cast<float>(reverseBits(index)) * 2.3283064365386963e-10F};
}

glm::vec3 cubeDirection(std::uint32_t face, float u, float v) {
  glm::vec3 direction;
  switch (face) {
    case 0: direction = {1.0F, -v, -u}; break;
    case 1: direction = {-1.0F, -v, u}; break;
    case 2: direction = {u, 1.0F, v}; break;
    case 3: direction = {u, -1.0F, -v}; break;
    case 4: direction = {u, -v, 1.0F}; break;
    default: direction = {-u, -v, -1.0F}; break;
  }
  return glm::normalize(direction);
}

void tangentFrame(const glm::vec3& normal, glm::vec3& tangent, glm::vec3& bitangent) {
  const glm::vec3 helper = std::abs(normal.y) < 0.999F
    ? glm::vec3(0.0F, 1.0F, 0.0F) : glm::vec3(1.0F, 0.0F, 0.0F);
  tangent = glm::normalize(glm::cross(helper, normal));
  bitangent = glm::normalize(glm::cross(normal, tangent));
}

glm::vec3 importanceSampleGgx(const glm::vec2& xi, const glm::vec3& normal, float roughness) {
  const float alpha = roughness * roughness;
  const float alphaSquared = alpha * alpha;
  const float phi = kTwoPi * xi.x;
  const float denominator = 1.0F + (alphaSquared - 1.0F) * xi.y;
  const float cosTheta = std::sqrt(std::max((1.0F - xi.y) / std::max(denominator, 1.0e-7F), 0.0F));
  const float sinTheta = std::sqrt(std::max(1.0F - cosTheta * cosTheta, 0.0F));
  const glm::vec3 halfVector{
    std::cos(phi) * sinTheta,
    std::sin(phi) * sinTheta,
    cosTheta
  };
  glm::vec3 tangent, bitangent;
  tangentFrame(normal, tangent, bitangent);
  return glm::normalize(tangent * halfVector.x +
                        bitangent * halfVector.y +
                        normal * halfVector.z);
}

float geometrySchlickGgxIbl(float nDotV, float roughness) {
  const float k = roughness * roughness * 0.5F;
  return nDotV / std::max(nDotV * (1.0F - k) + k, 1.0e-6F);
}

glm::vec2 integrateBrdf(float nDotV, float roughness, std::uint32_t sampleCount) {
  const glm::vec3 normal(0.0F, 0.0F, 1.0F);
  const glm::vec3 view(std::sqrt(std::max(1.0F - nDotV * nDotV, 0.0F)), 0.0F, nDotV);
  float accumulatedA = 0.0F;
  float accumulatedB = 0.0F;
  for (std::uint32_t sample = 0; sample < sampleCount; ++sample) {
    const glm::vec3 halfVector = importanceSampleGgx(hammersley(sample, sampleCount),
                                                     normal, std::max(roughness, 0.001F));
    const glm::vec3 light = glm::normalize(2.0F * glm::dot(view, halfVector) *
                                           halfVector - view);
    const float nDotL = std::max(light.z, 0.0F);
    const float nDotH = std::max(halfVector.z, 0.0F);
    const float vDotH = std::max(glm::dot(view, halfVector), 0.0F);
    if (nDotL <= 0.0F || nDotH <= 0.0F) continue;

    const float geometry = geometrySchlickGgxIbl(nDotV, roughness) *
                           geometrySchlickGgxIbl(nDotL, roughness);
    const float visibility = (geometry * vDotH) /
                             std::max(nDotH * nDotV, 1.0e-6F);
    const float fresnel = std::pow(1.0F - vDotH, 5.0F);
    accumulatedA += (1.0F - fresnel) * visibility;
    accumulatedB += fresnel * visibility;
  }
  const float reciprocal = 1.0F / static_cast<float>(sampleCount);
  return {accumulatedA * reciprocal, accumulatedB * reciprocal};
}

bool validSettings(const IblGenerationSettings& settings) {
  return settings.environmentSize >= 2U && settings.environmentSize <= 1024U &&
    settings.irradianceSize >= 2U && settings.irradianceSize <= 128U &&
    settings.prefilteredSize >= 2U && settings.prefilteredSize <= 1024U &&
    settings.prefilteredMipLevels >= 1U && settings.prefilteredMipLevels <= 11U &&
    settings.brdfSize >= 4U && settings.brdfSize <= 512U &&
    settings.sampleCount >= 8U && settings.sampleCount <= 1024U;
}

} // namespace

IblGenerationSettings iblSettingsForQuality(IblQualityPreset quality) noexcept {
  switch (sanitizeIblQualityPreset(quality)) {
    case IblQualityPreset::Performance:
      return {64U, 8U, 64U, 7U, 32U, 32U};
    case IblQualityPreset::High:
      return {256U, 32U, 256U, 9U, 128U, 128U};
    case IblQualityPreset::Balanced:
    default:
      return {128U, 16U, 128U, 8U, 64U, 64U};
  }
}

glm::vec3 RadianceHdrImage::sample(glm::vec3 direction) const {
  if (width == 0U || height == 0U || pixels.size() !=
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) return glm::vec3(0.0F);

  const float lengthSquared = glm::dot(direction, direction);
  if (!std::isfinite(lengthSquared) || lengthSquared < 1.0e-12F) return glm::vec3(0.0F);
  direction *= glm::inversesqrt(lengthSquared);

  float u = std::atan2(direction.z, direction.x) / kTwoPi + 0.5F;
  u -= std::floor(u);
  const float v = std::acos(std::clamp(direction.y, -1.0F, 1.0F)) / kPi;

  const float x = u * static_cast<float>(width) - 0.5F;
  const float y = v * static_cast<float>(height) - 0.5F;
  const int x0 = static_cast<int>(std::floor(x));
  const int y0 = static_cast<int>(std::floor(y));
  const float fx = x - static_cast<float>(x0);
  const float fy = y - static_cast<float>(y0);

  const auto wrapX = [this](int coordinate) {
    const int size = static_cast<int>(width);
    const int wrapped = coordinate % size;
    return static_cast<std::uint32_t>(wrapped < 0 ? wrapped + size : wrapped);
  };
  const auto clampY = [this](int coordinate) {
    return static_cast<std::uint32_t>(std::clamp(coordinate, 0, static_cast<int>(height) - 1));
  };
  const auto at = [this](std::uint32_t px, std::uint32_t py) {
    return pixels[static_cast<std::size_t>(py) * width + px];
  };

  const glm::vec3 top = glm::mix(at(wrapX(x0), clampY(y0)),
                                  at(wrapX(x0 + 1), clampY(y0)), fx);
  const glm::vec3 bottom = glm::mix(at(wrapX(x0), clampY(y0 + 1)),
                                     at(wrapX(x0 + 1), clampY(y0 + 1)), fx);
  return glm::max(glm::mix(top, bottom, fy), glm::vec3(0.0F));
}

bool loadRadianceHdr(const std::filesystem::path& path,
                     RadianceHdrImage& image,
                     std::string* error) {
  image = {};
  std::ifstream stream(path, std::ios::binary);
  if (!stream.is_open()) {
    setError(error, "Could not open Radiance HDR file: " + path.string());
    return false;
  }

  std::string line;
  if (!std::getline(stream, line) ||
      (line.rfind("#?RADIANCE", 0) != 0 && line.rfind("#?RGBE", 0) != 0)) {
    setError(error, "File is not a Radiance RGBE HDR image.");
    return false;
  }
  bool supportedFormat = false;
  bool foundHeaderEnd = false;
  while (std::getline(stream, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) {
      foundHeaderEnd = true;
      break;
    }
    if (line == "FORMAT=32-bit_rle_rgbe" || line == "FORMAT=32-bit_rgbe") {
      supportedFormat = true;
    }
  }
  if (!foundHeaderEnd || !supportedFormat || !std::getline(stream, line)) {
    setError(error, "Radiance HDR header is incomplete or uses an unsupported pixel format.");
    return false;
  }
  if (!line.empty() && line.back() == '\r') line.pop_back();

  std::istringstream resolution(line);
  std::string yToken, xToken;
  std::uint32_t height = 0, width = 0;
  if (!(resolution >> yToken >> height >> xToken >> width) ||
      (yToken != "-Y" && yToken != "+Y") ||
      (xToken != "+X" && xToken != "-X") ||
      width == 0U || height == 0U ||
      width > 16384U || height > 8192U ||
      static_cast<std::uint64_t>(width) * height > 16ULL * 1024ULL * 1024ULL) {
    setError(error, "Radiance HDR dimensions or orientation are invalid or exceed the 16M-pixel limit.");
    return false;
  }

  try {
    image.pixels.resize(static_cast<std::size_t>(width) * height);
  } catch (const std::bad_alloc&) {
    setError(error, "Not enough memory to decode the Radiance HDR image.");
    return false;
  }

  std::array<std::vector<std::uint8_t>, 4> channels;
  std::vector<std::array<std::uint8_t, 4>> scanline(width);
  std::array<std::uint8_t, 4> oldPrevious{};
  std::uint32_t oldRunRemaining = 0U;
  std::uint32_t oldRunShift = 0U;

  for (std::uint32_t fileY = 0; fileY < height; ++fileY) {
    if (!readRadianceScanline(stream, width, channels, scanline,
                              oldPrevious, oldRunRemaining, oldRunShift)) {
      image = {};
      setError(error, "Radiance HDR scanline is truncated or has invalid RLE data.");
      return false;
    }
    const std::uint32_t y = yToken == "-Y" ? fileY : height - 1U - fileY;
    for (std::uint32_t fileX = 0; fileX < width; ++fileX) {
      const std::uint32_t x = xToken == "+X" ? fileX : width - 1U - fileX;
      image.pixels[static_cast<std::size_t>(y) * width + x] = rgbeToLinear(scanline[fileX]);
    }
  }

  image.width = width;
  image.height = height;
  if (!image.pixels.empty()) {
    for (const auto& pixel : image.pixels) {
      if (!std::isfinite(pixel.x) || !std::isfinite(pixel.y) || !std::isfinite(pixel.z)) {
        image = {};
        setError(error, "Radiance HDR contained non-finite pixel data.");
        return false;
      }
    }
  }
  return true;
}

bool generateIblCpuMaps(const RadianceHdrImage& source,
                        IblCpuMaps& output,
                        const IblGenerationSettings& settings,
                        std::string* error) {
  output = {};
  if (source.width == 0U || source.height == 0U ||
      source.pixels.size() != static_cast<std::size_t>(source.width) * source.height ||
      !validSettings(settings)) {
    setError(error, "IBL source image or generation settings are invalid.");
    return false;
  }

  try {
    output.environmentSize = settings.environmentSize;
    output.irradianceSize = settings.irradianceSize;
    output.prefilteredSize = settings.prefilteredSize;
    output.prefilteredMipLevels = std::min(settings.prefilteredMipLevels,
      static_cast<std::uint32_t>(std::floor(std::log2(static_cast<float>(settings.prefilteredSize)))) + 1U);
    output.brdfSize = settings.brdfSize;

    const std::size_t envPixels = static_cast<std::size_t>(settings.environmentSize) *
                                  settings.environmentSize * 6U;
    output.environmentFaces.reserve(envPixels);
    for (std::uint32_t face = 0; face < 6U; ++face) {
      for (std::uint32_t y = 0; y < settings.environmentSize; ++y) {
        for (std::uint32_t x = 0; x < settings.environmentSize; ++x) {
          const float u = (2.0F * (static_cast<float>(x) + 0.5F) /
                           static_cast<float>(settings.environmentSize)) - 1.0F;
          const float v = (2.0F * (static_cast<float>(y) + 0.5F) /
                           static_cast<float>(settings.environmentSize)) - 1.0F;
          const glm::vec3 color = source.sample(cubeDirection(face, u, v));
          output.environmentFaces.emplace_back(color, 1.0F);
        }
      }
    }

    const std::uint32_t irradianceSamples = settings.sampleCount;
    output.irradianceFaces.reserve(static_cast<std::size_t>(settings.irradianceSize) *
                                   settings.irradianceSize * 6U);
    for (std::uint32_t face = 0; face < 6U; ++face) {
      for (std::uint32_t y = 0; y < settings.irradianceSize; ++y) {
        for (std::uint32_t x = 0; x < settings.irradianceSize; ++x) {
          const float u = (2.0F * (static_cast<float>(x) + 0.5F) /
                           static_cast<float>(settings.irradianceSize)) - 1.0F;
          const float v = (2.0F * (static_cast<float>(y) + 0.5F) /
                           static_cast<float>(settings.irradianceSize)) - 1.0F;
          const glm::vec3 normal = cubeDirection(face, u, v);
          glm::vec3 tangent, bitangent;
          tangentFrame(normal, tangent, bitangent);
          glm::vec3 accumulated(0.0F);
          for (std::uint32_t sample = 0; sample < irradianceSamples; ++sample) {
            const glm::vec2 xi = hammersley(sample, irradianceSamples);
            const float radius = std::sqrt(xi.x);
            const float phi = kTwoPi * xi.y;
            const glm::vec3 localDirection{
              radius * std::cos(phi),
              radius * std::sin(phi),
              std::sqrt(std::max(1.0F - xi.x, 0.0F))
            };
            const glm::vec3 direction = glm::normalize(
              tangent * localDirection.x + bitangent * localDirection.y +
              normal * localDirection.z);
            accumulated += source.sample(direction);
          }
          const glm::vec3 irradiance = (kPi / static_cast<float>(irradianceSamples)) * accumulated;
          output.irradianceFaces.emplace_back(irradiance, 1.0F);
        }
      }
    }

    for (std::uint32_t mip = 0; mip < output.prefilteredMipLevels; ++mip) {
      const std::uint32_t mipSize = std::max(1U, settings.prefilteredSize >> mip);
      const float roughness = output.prefilteredMipLevels > 1U
        ? static_cast<float>(mip) / static_cast<float>(output.prefilteredMipLevels - 1U)
        : 0.0F;
      const std::uint32_t samples = settings.sampleCount;
      for (std::uint32_t face = 0; face < 6U; ++face) {
        for (std::uint32_t y = 0; y < mipSize; ++y) {
          for (std::uint32_t x = 0; x < mipSize; ++x) {
            const float u = (2.0F * (static_cast<float>(x) + 0.5F) /
                             static_cast<float>(mipSize)) - 1.0F;
            const float v = (2.0F * (static_cast<float>(y) + 0.5F) /
                             static_cast<float>(mipSize)) - 1.0F;
            const glm::vec3 normal = cubeDirection(face, u, v);
            if (roughness <= 0.001F) {
              output.prefilteredFaces.emplace_back(source.sample(normal), 1.0F);
              continue;
            }
            glm::vec3 accumulated(0.0F);
            float totalWeight = 0.0F;
            for (std::uint32_t sample = 0; sample < samples; ++sample) {
              const glm::vec3 halfVector = importanceSampleGgx(
                hammersley(sample, samples), normal, roughness);
              const glm::vec3 light = glm::normalize(
                2.0F * glm::dot(normal, halfVector) * halfVector - normal);
              const float nDotL = std::max(glm::dot(normal, light), 0.0F);
              if (nDotL > 0.0F) {
                accumulated += source.sample(light) * nDotL;
                totalWeight += nDotL;
              }
            }
            const glm::vec3 color = totalWeight > 1.0e-6F
              ? accumulated / totalWeight : source.sample(normal);
            output.prefilteredFaces.emplace_back(color, 1.0F);
          }
        }
      }
    }

    output.brdfLut.reserve(static_cast<std::size_t>(settings.brdfSize) * settings.brdfSize);
    for (std::uint32_t y = 0; y < settings.brdfSize; ++y) {
      const float roughness = (static_cast<float>(y) + 0.5F) /
                              static_cast<float>(settings.brdfSize);
      for (std::uint32_t x = 0; x < settings.brdfSize; ++x) {
        const float nDotV = std::max((static_cast<float>(x) + 0.5F) /
                                     static_cast<float>(settings.brdfSize), 0.001F);
        const glm::vec2 integrated = integrateBrdf(nDotV, roughness, settings.sampleCount);
        output.brdfLut.emplace_back(integrated.x, integrated.y, 0.0F, 1.0F);
      }
    }
  } catch (const std::bad_alloc&) {
    output = {};
    setError(error, "Not enough memory to generate the IBL cubemaps and BRDF LUT.");
    return false;
  } catch (const std::exception& exception) {
    output = {};
    setError(error, std::string("IBL generation failed: ") + exception.what());
    return false;
  }

  return true;
}

} // namespace rage::render
