#include "render/PointShadowCubemap.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <glm/gtc/matrix_transform.hpp>

namespace {
void require(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}

bool near(float a, float b, float epsilon = 1.0e-4F) {
  return std::abs(a - b) <= epsilon;
}

bool nearVector(const glm::vec3& a, const glm::vec3& b, float epsilon = 1.0e-4F) {
  return glm::length(a - b) <= epsilon;
}
}

int main() {
  using namespace rage::render;
  constexpr std::array faces{
    PointShadowCubeFace::PositiveX, PointShadowCubeFace::NegativeX,
    PointShadowCubeFace::PositiveY, PointShadowCubeFace::NegativeY,
    PointShadowCubeFace::PositiveZ, PointShadowCubeFace::NegativeZ
  };
  constexpr std::array<glm::vec2, 5> interiorUvs{{
    {0.5F, 0.5F}, {0.1F, 0.1F}, {0.9F, 0.1F}, {0.1F, 0.9F}, {0.9F, 0.9F}
  }};

  for (const auto face : faces) {
    const auto basis = pointShadowFaceBasis(face);
    require(near(glm::length(basis.direction), 1.0F) &&
            near(glm::length(basis.up), 1.0F) &&
            near(glm::dot(basis.direction, basis.up), 0.0F),
            "Every cube face must have an orthonormal forward/up basis.");

    for (const auto& uv : interiorUvs) {
      const glm::vec3 direction = pointShadowDirectionFromFaceUv(face, uv);
      const auto projection = pointShadowProjectDirection(direction);
      require(projection.face == face,
              "An interior face coordinate must project back to the same cube face.");
      require(near(projection.uv.x, uv.x) && near(projection.uv.y, uv.y),
              "Face UV projection must round-trip without orientation flips.");
      require(nearVector(pointShadowDirectionFromFaceUv(projection.face, projection.uv),
                         direction),
              "Face-to-direction conversion must preserve the normalized ray.");

      // Vulkan cube lookup uses the face-local (s,t) axes from the standard
      // cube mapping. The shadow camera must project a matching direction to
      // the same normalized image UV with a positive-height Vulkan viewport.
      const glm::mat4 view = glm::lookAt(glm::vec3(0.0F),
        basis.direction, basis.up);
      const glm::mat4 projectionMatrix = glm::perspective(
        glm::radians(90.0F), 1.0F, 0.05F, 100.0F);
      const glm::vec4 clip = projectionMatrix * view * glm::vec4(direction, 1.0F);
      const glm::vec2 framebufferUv = glm::vec2(clip) / clip.w * 0.5F + 0.5F;
      require(near(framebufferUv.x, uv.x) && near(framebufferUv.y, uv.y),
              "Face view-projection must match the Vulkan samplerCubeArray face UV orientation.");
    }
  }

  // A filter tap just outside +X's right edge must naturally land on -Z.
  const glm::vec3 positiveXEdge =
    pointShadowDirectionFromFaceUv(PointShadowCubeFace::PositiveX, {0.995F, 0.5F});
  const glm::vec3 crossedEdge =
    pointShadowOffsetDirection(positiveXEdge, {1.0F, 0.0F}, 0.02F);
  require(pointShadowProjectDirection(positiveXEdge).face == PointShadowCubeFace::PositiveX &&
          pointShadowProjectDirection(crossedEdge).face == PointShadowCubeFace::NegativeZ,
          "Direction-space PCF taps must cross a cube edge instead of clamping to one face.");

  // The two representations of the same seam ray must converge to the same direction.
  const glm::vec3 fromPositiveX =
    pointShadowDirectionFromFaceUv(PointShadowCubeFace::PositiveX, {1.0001F, 0.37F});
  const glm::vec3 fromNegativeZ =
    pointShadowDirectionFromFaceUv(PointShadowCubeFace::NegativeZ, {0.0001F, 0.37F});
  require(nearVector(fromPositiveX, fromNegativeZ),
          "Adjacent cube faces must agree on their shared edge orientation.");

  for (const glm::vec3 direction : {
         glm::vec3( 1.0F,  0.0F,  0.0F), glm::vec3(-1.0F,  0.0F,  0.0F),
         glm::vec3( 0.0F,  1.0F,  0.0F), glm::vec3( 0.0F, -1.0F,  0.0F),
         glm::vec3( 0.0F,  0.0F,  1.0F), glm::vec3( 0.0F,  0.0F, -1.0F),
         glm::vec3( 1.0F,  1.0F,  1.0F), glm::vec3(-1.0F, -1.0F, -1.0F)}) {
    const float radialDepth = encodePointShadowRadialDepth(25.0F, 100.0F);
    const glm::vec3 filtered = pointShadowOffsetDirection(direction, {0.3F, -0.7F}, 0.01F);
    require(std::isfinite(filtered.x) && std::isfinite(filtered.y) &&
            std::isfinite(filtered.z) && near(glm::length(filtered), 1.0F),
            "Direction-space filter basis must remain finite at face centres, edges and corners.");
    require(near(radialDepth, 0.25F),
            "Radial depth must be independent of which cube face stores the sample.");
  }

  const float texelRadius = pointShadowAngularRadiusFromTexels(2.0F, 1024U);
  require(texelRadius > 0.0F && texelRadius < 0.01F &&
          pointShadowAngularRadiusFromTexels(0.0F, 1024U) == 0.0F,
          "PCF radius must convert to a bounded angular footprint.");

  require(pointShadowRadialDepthOccludes(50.0F, 0.40F, 100.0F, 0.01F),
          "A nearer radial blocker must occlude a receiver beyond the configured bias.");
  require(!pointShadowRadialDepthOccludes(40.0F, 0.40F, 100.0F, 0.01F),
          "A receiver at the stored radial depth must not self-shadow.");
  require(!pointShadowRadialDepthOccludes(50.0F, 0.40F, 100.0F,
                                           std::numeric_limits<float>::quiet_NaN()),
          "Non-finite shadow bias must fail open rather than create a black leak.");

  PointShadowSettings settings{};
  settings.resolution = 700U;
  settings.nearPlane = std::numeric_limits<float>::quiet_NaN();
  settings.farPlane = std::numeric_limits<float>::infinity();
  settings.depthBias = -1.0F;
  settings.pcfRadiusTexels = 99.0F;
  settings.pcfSamples = 1U;
  settings = sanitizePointShadowSettings(settings);
  require(settings.resolution == 1024U && near(settings.nearPlane, 0.05F) &&
          near(settings.farPlane, 100.0F) && near(settings.depthBias, 0.0F) &&
          near(settings.pcfRadiusTexels, 8.0F) && settings.pcfSamples == 4U,
          "Point-shadow settings must clamp invalid inputs to safe, deterministic values.");

  std::cout << "PASS: point-shadow cubemap face continuity, direction-space filtering and radial depth\n";
  return 0;
}
