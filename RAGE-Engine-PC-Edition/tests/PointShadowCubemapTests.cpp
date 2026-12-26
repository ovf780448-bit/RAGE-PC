#include "render/PointShadowCubemap.hpp"

#include <algorithm>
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
        pointShadowFaceFieldOfViewRadians(512U), 1.0F, 0.05F, 100.0F);
      const glm::vec4 clip = projectionMatrix * view * glm::vec4(direction, 1.0F);
      const glm::vec2 framebufferUv = glm::vec2(clip) / clip.w * 0.5F + 0.5F;
      const glm::vec2 guardedUv = pointShadowGuardedFaceUv(uv, 512U);
      require(near(framebufferUv.x, guardedUv.x) && near(framebufferUv.y, guardedUv.y),
              "Expanded face projection must map canonical rays into the guarded interior.");
    }
  }

  // Frisvad's frame must remain orthonormal and stable around the old +/-Y cutoff.
  for (const float poleSign : {-1.0F, 1.0F}) {
    const glm::vec3 below = safePointShadowDirection({
      std::sqrt(1.0F - 0.998999F * 0.998999F - 0.01F * 0.01F),
      poleSign * 0.998999F, 0.01F
    });
    const glm::vec3 above = safePointShadowDirection({
      std::sqrt(1.0F - 0.999001F * 0.999001F - 0.01F * 0.01F),
      poleSign * 0.999001F, 0.01F
    });
    const auto frameBelow = pointShadowTangentFrame(below);
    const auto frameAbove = pointShadowTangentFrame(above);
    require(near(glm::length(frameBelow.tangent), 1.0F) &&
            near(glm::length(frameBelow.bitangent), 1.0F) &&
            std::abs(glm::dot(frameBelow.tangent, below)) < 1.0e-4F &&
            std::abs(glm::dot(frameBelow.bitangent, below)) < 1.0e-4F &&
            std::abs(glm::dot(frameBelow.tangent, frameBelow.bitangent)) < 1.0e-4F,
            "Point-shadow tangent frames must be orthonormal near both Y poles.");
    require(glm::dot(frameBelow.tangent, frameAbove.tangent) > 0.999F &&
            glm::dot(frameBelow.bitangent, frameAbove.bitangent) > 0.999F,
            "Crossing the old Y-pole threshold must not rotate the Poisson frame abruptly.");
  }
  const auto southPoleFrame = pointShadowTangentFrame({0.0F, 0.0F, -1.0F});
  require(std::isfinite(southPoleFrame.tangent.x) &&
          std::isfinite(southPoleFrame.bitangent.z) &&
          std::abs(glm::dot(southPoleFrame.tangent, southPoleFrame.bitangent)) < 1.0e-4F,
          "The tangent-frame singular pole must use a finite orthogonal fallback.");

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


  // Verify that explicit face addressing matches the actual Vulkan-facing
  // view/projection for rays shared by adjacent faces.
  const auto verifyFaceProjection = [](PointShadowCubeFace face,
                                  const glm::vec3& direction) {
    const auto mapping = pointShadowProjectDirectionToFace(direction, face);
    const glm::vec2 expected = pointShadowGuardedFaceUv(mapping.uv, 512U);
    const auto basis = pointShadowFaceBasis(face);
    const glm::mat4 view = glm::lookAt(
      glm::vec3(0.0F), basis.direction, basis.up);
    const glm::mat4 projection = glm::perspective(
      pointShadowFaceFieldOfViewRadians(512U), 1.0F, 0.05F, 100.0F);
    const glm::vec4 clip = projection * view * glm::vec4(direction, 1.0F);
    require(clip.w > 0.0F,
            "Every overlapping face camera must see the shared ray in front of it.");
    const glm::vec2 actual = glm::vec2(clip) / clip.w * 0.5F + 0.5F;
    require(near(actual.x, expected.x, 2.0e-4F) &&
            near(actual.y, expected.y, 2.0e-4F),
            "Shader face addressing must match the guarded Vulkan view-projection at seams.");
  };

  // Check the four oriented edges of every face. Each ray starts just beyond
  // the canonical face boundary but remains inside the two-texel overlap.
  const float edgeSlope = pointShadowGuardBandSlope(512U);
  const float edgeOutside = edgeSlope * 0.25F;
  constexpr std::array<float, 5> edgePositions{{
    0.05F, 0.25F, 0.50F, 0.75F, 0.95F
  }};
  for (const auto face : faces) {
    for (const float alongEdge : edgePositions) {
      const std::array<glm::vec2, 4> outsideEdges{{
        {-edgeOutside, alongEdge}, {1.0F + edgeOutside, alongEdge},
        {alongEdge, -edgeOutside}, {alongEdge, 1.0F + edgeOutside}
      }};
      for (const auto& outsideUv : outsideEdges) {
        const glm::vec3 direction = pointShadowDirectionFromFaceUv(face, outsideUv);
        const auto selectedFace = pointShadowProjectDirection(direction);
        const auto sourceProjection = pointShadowProjectDirectionToFace(direction, face);
        const auto sourceGuarded = pointShadowGuardedFaceUv(sourceProjection.uv, 512U);
        const auto selectedGuarded = pointShadowGuardedFaceUv(selectedFace.uv, 512U);
        require(selectedFace.face != face,
                "Every oriented edge probe must select the adjacent cube face.");
        require(sourceGuarded.x >= 0.0F && sourceGuarded.x <= 1.0F &&
                sourceGuarded.y >= 0.0F && sourceGuarded.y <= 1.0F &&
                selectedGuarded.x >= 0.0F && selectedGuarded.x <= 1.0F &&
                selectedGuarded.y >= 0.0F && selectedGuarded.y <= 1.0F,
                "Both face projections must keep shared-edge rays inside the guard band.");
        verifyFaceProjection(face, direction);
        verifyFaceProjection(selectedFace.face, direction);

        glm::vec2 insideUv = outsideUv;
        if (outsideUv.x < 0.0F) insideUv.x = -outsideUv.x;
        else if (outsideUv.x > 1.0F) insideUv.x = 2.0F - outsideUv.x;
        else if (outsideUv.y < 0.0F) insideUv.y = -outsideUv.y;
        else insideUv.y = 2.0F - outsideUv.y;
        const glm::vec3 sourceDirection = pointShadowDirectionFromFaceUv(face, insideUv);
        const float cosine = std::clamp(glm::dot(sourceDirection, direction), -1.0F, 1.0F);
        const float angularStep = std::acos(cosine);
        const glm::vec3 tangentDelta = direction - sourceDirection * cosine;
        const glm::vec3 tangentUnit = glm::normalize(tangentDelta);
        const auto tangentFrame = pointShadowTangentFrame(sourceDirection);
        const glm::vec2 poisson{
          glm::dot(tangentUnit, tangentFrame.tangent),
          glm::dot(tangentUnit, tangentFrame.bitangent)
        };
        const glm::vec3 filteredTap = pointShadowOffsetDirection(
          sourceDirection, poisson, angularStep);
        require(nearVector(filteredTap, direction, 2.0e-4F) &&
                pointShadowProjectDirection(filteredTap).face == selectedFace.face,
                "Direction-space Poisson taps must cross every oriented cube edge correctly.");
      }
    }
  }

  // Every corner ray must fit inside all three face guard bands.
  for (const float sx : {-1.0F, 1.0F}) {
    for (const float sy : {-1.0F, 1.0F}) {
      for (const float sz : {-1.0F, 1.0F}) {
        const glm::vec3 corner = safePointShadowDirection({sx, sy, sz});
        const std::array cornerFaces{
          sx > 0.0F ? PointShadowCubeFace::PositiveX : PointShadowCubeFace::NegativeX,
          sy > 0.0F ? PointShadowCubeFace::PositiveY : PointShadowCubeFace::NegativeY,
          sz > 0.0F ? PointShadowCubeFace::PositiveZ : PointShadowCubeFace::NegativeZ
        };
        for (const auto face : cornerFaces) {
          const auto projection = pointShadowProjectDirectionToFace(corner, face);
          const auto guarded = pointShadowGuardedFaceUv(projection.uv, 512U);
          require(guarded.x >= 0.0F && guarded.x <= 1.0F &&
                  guarded.y >= 0.0F && guarded.y <= 1.0F,
                  "All three face projections must include each cube corner ray.");
          verifyFaceProjection(face, corner);
        }
      }
    }
  }

  const float guardSlope = pointShadowGuardBandSlope(512U);
  const float guardedFov = pointShadowFaceFieldOfViewRadians(512U);
  require(near(guardSlope, 4.0F / 512.0F) &&
          guardedFov > glm::radians(90.0F) &&
          guardedFov < glm::radians(100.0F),
          "Point-shadow face projection must widen only enough for its guard band.");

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
