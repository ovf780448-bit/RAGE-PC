#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outReflectionDelta;

layout(set = 0, binding = 0, std140) uniform ScreenSpaceData {
  mat4 inverseViewProjection;
  mat4 viewProjection;
  vec4 cameraPosition;
  vec4 viewportUvTransform;
  vec4 screenInfo;       // full-resolution width, height, reciprocal width, reciprocal height
  vec4 traceParameters;  // SSR max distance, depth thickness, SSGI radius in pixels, SSGI enabled flag (0/1)
} ss;

layout(set = 0, binding = 1) uniform sampler2D hdrScene;
layout(set = 0, binding = 2) uniform sampler2D sceneDepth;
layout(set = 0, binding = 3) uniform sampler2D normalRoughness;
layout(set = 0, binding = 4) uniform sampler2D albedoMetallic;
layout(set = 0, binding = 5) uniform samplerCube prefilteredEnvironment;
layout(set = 0, binding = 6) uniform sampler2D brdfIntegrationLut;
layout(set = 0, binding = 7) uniform sampler2D depthHierarchy;

const float PI = 3.14159265359;
const int MAX_STEPS = 96;
const int BINARY_REFINEMENT_STEPS = 5;

vec3 reconstructWorldPosition(vec2 sceneUv, float depth) {
  vec2 ndc = sceneUv * 2.0 - 1.0;
  vec4 world = ss.inverseViewProjection * vec4(ndc, depth, 1.0);
  float safeW = abs(world.w) < 1.0e-6
    ? (world.w < 0.0 ? -1.0e-6 : 1.0e-6) : world.w;
  return world.xyz / safeW;
}

bool insideViewport(vec2 sceneUv) {
  vec2 local = (sceneUv - ss.viewportUvTransform.xy) /
               max(ss.viewportUvTransform.zw, vec2(1.0e-6));
  return all(greaterThanEqual(local, vec2(0.001))) &&
         all(lessThanEqual(local, vec2(0.999)));
}

bool projectWorld(vec3 worldPosition, out vec2 sceneUv, out float depth) {
  vec4 clip = ss.viewProjection * vec4(worldPosition, 1.0);
  if (clip.w <= 1.0e-5) return false;
  vec3 ndc = clip.xyz / clip.w;
  sceneUv = ndc.xy * 0.5 + 0.5;
  depth = ndc.z;
  return depth > 0.0 && depth < 1.0 && insideViewport(sceneUv);
}

float edgeFade(vec2 sceneUv) {
  vec2 local = (sceneUv - ss.viewportUvTransform.xy) /
               max(ss.viewportUvTransform.zw, vec2(1.0e-6));
  float edge = min(min(local.x, local.y), min(1.0 - local.x, 1.0 - local.y));
  return smoothstep(0.0, 0.075, edge);
}

float depthDeltaAt(vec3 rayPosition, vec2 sceneUv, out vec3 surfacePosition) {
  float depth = texture(sceneDepth, sceneUv).r;
  if (depth >= 0.999999) {
    surfacePosition = vec3(0.0);
    return -1.0;
  }
  surfacePosition = reconstructWorldPosition(sceneUv, depth);
  return length(rayPosition - ss.cameraPosition.xyz) -
         length(surfacePosition - ss.cameraPosition.xyz);
}

void main() {
  if (ss.traceParameters.x <= 0.0) {
    outReflectionDelta = vec4(0.0);
    return;
  }
  vec2 sceneUv = ss.viewportUvTransform.xy + uv * ss.viewportUvTransform.zw;
  float depth = texture(sceneDepth, sceneUv).r;
  if (depth >= 0.999999) {
    outReflectionDelta = vec4(0.0);
    return;
  }

  vec4 surface = texture(normalRoughness, sceneUv);
  vec3 normal = normalize(surface.xyz);
  float roughness = clamp(surface.w, 0.045, 1.0);
  if (roughness >= 0.92) {
    outReflectionDelta = vec4(0.0);
    return;
  }

  vec3 worldPosition = reconstructWorldPosition(sceneUv, depth);
  vec3 viewDirection = normalize(ss.cameraPosition.xyz - worldPosition);
  vec3 reflectionDirection = normalize(reflect(-viewDirection, normal));
  if (dot(reflectionDirection, normal) <= 0.0) {
    outReflectionDelta = vec4(0.0);
    return;
  }

  float maxDistance = clamp(ss.traceParameters.x, 2.0, 200.0);
  float thickness = clamp(ss.traceParameters.y, 0.01, 1.0);
  vec3 rayOrigin = worldPosition + normal * max(0.025, length(worldPosition - ss.cameraPosition.xyz) * 0.0005)
                   + reflectionDirection * 0.02;

  float previousT = 0.0;
  float currentT = 0.0;
  vec2 hitUv = vec2(0.0);
  vec3 hitPosition = vec3(0.0);
  bool hit = false;
  int currentMip = max(textureQueryLevels(depthHierarchy) - 1, 0);

  // Hierarchical-Z traversal. Coarse cells whose nearest surface is still
  // behind the ray are skipped in screen space; possible intersections descend
  // toward mip zero before the full-resolution thickness test.
  for (int stepIndex = 0; stepIndex < MAX_STEPS; ++stepIndex) {
    if (currentT >= maxDistance) break;
    vec3 rayPosition = rayOrigin + reflectionDirection * currentT;
    vec2 sampleUv;
    float rayDepth;
    if (!projectWorld(rayPosition, sampleUv, rayDepth)) break;

    vec2 depthRange = textureLod(depthHierarchy, sampleUv, float(currentMip)).rg;
    vec3 thicknessProbe = rayPosition + reflectionDirection * thickness;
    vec2 thicknessUv;
    float thicknessDepth;
    float depthTolerance = 0.00002;
    if (projectWorld(thicknessProbe, thicknessUv, thicknessDepth)) {
      depthTolerance = max(abs(thicknessDepth - rayDepth), depthTolerance);
    }

    // The ray is in front of every surface in this cell. Estimate its screen
    // velocity and advance past the cell footprint instead of stepping uniformly.
    if (rayDepth < depthRange.x - depthTolerance) {
      vec2 nextUv;
      float nextDepth;
      float probeDistance = max(thickness, 0.05);
      float pixelsPerWorldUnit = 0.01;
      if (projectWorld(rayPosition + reflectionDirection * probeDistance,
                       nextUv, nextDepth)) {
        pixelsPerWorldUnit = length((nextUv - sampleUv) * ss.screenInfo.xy) /
                             probeDistance;
      }
      float cellPixels = 2.0 * exp2(float(currentMip));
      float advance = clamp(cellPixels * 0.75 / max(pixelsPerWorldUnit, 0.01),
                            max(thickness * 0.25, 0.02), maxDistance * 0.1);
      previousT = currentT;
      currentT += advance;
      currentMip = min(currentMip + 1, max(textureQueryLevels(depthHierarchy) - 1, 0));
      continue;
    }

    if (currentMip > 0) {
      --currentMip;
      continue;
    }

    // Mip zero contains a conservative 2x2 full-resolution depth interval.
    // Confirm against the actual depth texel before accepting the hit.
    float sceneZ = texture(sceneDepth, sampleUv).r;
    if (sceneZ < 0.999999 && rayDepth >= sceneZ) {
      vec3 scenePosition;
      float delta = depthDeltaAt(rayPosition, sampleUv, scenePosition);
      if (delta >= 0.0 && delta <= thickness + currentT * 0.002) {
        float lowT = previousT;
        float highT = currentT;
        vec2 refinedUv = sampleUv;
        vec3 refinedPosition = scenePosition;
        for (int refine = 0; refine < BINARY_REFINEMENT_STEPS; ++refine) {
          float middleT = 0.5 * (lowT + highT);
          vec3 middlePosition = rayOrigin + reflectionDirection * middleT;
          vec2 middleUv;
          float middleDepth;
          if (!projectWorld(middlePosition, middleUv, middleDepth)) {
            highT = middleT;
            continue;
          }
          float middleSceneDepth = texture(sceneDepth, middleUv).r;
          if (middleSceneDepth >= 0.999999 || middleDepth <= middleSceneDepth) {
            lowT = middleT;
          } else {
            vec3 candidateSurface;
            float candidateDelta = depthDeltaAt(middlePosition, middleUv, candidateSurface);
            highT = middleT;
            if (candidateDelta >= 0.0 && candidateDelta <= thickness + middleT * 0.002) {
              refinedUv = middleUv;
              refinedPosition = candidateSurface;
            }
          }
        }
        currentT = highT;
        hitUv = refinedUv;
        hitPosition = refinedPosition;
        hit = true;
        break;
      }
    }

    // No exact hit in the finest cell: continue by a small projected pixel step.
    vec2 nextUv;
    float nextDepth;
    float probeDistance = max(thickness * 0.5, 0.025);
    float pixelsPerWorldUnit = 0.01;
    if (projectWorld(rayPosition + reflectionDirection * probeDistance,
                     nextUv, nextDepth)) {
      pixelsPerWorldUnit = length((nextUv - sampleUv) * ss.screenInfo.xy) /
                           probeDistance;
    }
    previousT = currentT;
    currentT += clamp(0.75 / max(pixelsPerWorldUnit, 0.01), 0.01, maxDistance * 0.02);
  }

  if (!hit) {
    outReflectionDelta = vec4(0.0);
    return;
  }

  vec4 material = texture(albedoMetallic, sceneUv);
  float metallic = clamp(material.a, 0.0, 1.0);
  vec3 baseColor = max(material.rgb, vec3(0.0));
  float nDotV = max(dot(normal, viewDirection), 0.001);
  vec3 f0 = mix(vec3(0.04), baseColor, metallic);
  // Keep the fallback Fresnel term identical to the PBR IBL shader so the
  // signed SSR delta cancels the same environment-specular estimate.
  vec3 fresnel = f0 + (max(vec3(1.0 - roughness), f0) - f0) *
                 pow(clamp(1.0 - nDotV, 0.0, 1.0), 5.0);
  vec2 brdf = texture(brdfIntegrationLut, vec2(nDotV, roughness)).rg;
  float maxMip = float(max(textureQueryLevels(prefilteredEnvironment) - 1, 0));
  vec3 environmentFallback = textureLod(
    prefilteredEnvironment, reflectionDirection, roughness * maxMip).rgb *
    (fresnel * brdf.x + brdf.y);
  // The PBR material shader blends to a sharp mip-zero environment sample at
  // very low roughness; mirror that exact fallback before computing the delta.
  vec3 sharpEnvironment = textureLod(prefilteredEnvironment, reflectionDirection, 0.0).rgb;
  environmentFallback = mix(environmentFallback, sharpEnvironment * fresnel,
                             1.0 - smoothstep(0.0, 0.08, roughness));

  vec3 hitRadiance = max(texture(hdrScene, hitUv).rgb, vec3(0.0));
  float distanceFade = 1.0 - smoothstep(maxDistance * 0.55, maxDistance, currentT);
  float roughnessFade = 1.0 - smoothstep(0.55, 0.92, roughness);
  float confidence = edgeFade(hitUv) * distanceFade * roughnessFade;
  confidence *= 1.0 - smoothstep(0.0, thickness * 2.0, length(hitPosition - (rayOrigin + reflectionDirection * currentT)));

  // Store a signed lighting delta: the compositor replaces only the fallback
  // environment specular estimate, rather than adding a second reflection layer.
  vec3 screenSpecular = hitRadiance * (fresnel * brdf.x + brdf.y);
  outReflectionDelta = vec4(screenSpecular - environmentFallback, clamp(confidence, 0.0, 1.0));
}
