#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outIndirectDiffuse;

layout(set = 0, binding = 0, std140) uniform ScreenSpaceData {
  mat4 inverseViewProjection;
  mat4 viewProjection;
  vec4 cameraPosition;
  vec4 viewportUvTransform;
  vec4 screenInfo;
  vec4 traceParameters; // SSR max distance, depth thickness, SSGI radius in pixels, SSGI enabled flag (0/1)
  mat4 previousViewProjection;
  vec4 temporalSettings; // history valid, history weight, depth threshold, normal threshold
  vec4 previousViewportUvTransform;
  vec4 frameInfo;
} ss;

layout(set = 0, binding = 1) uniform sampler2D hdrScene;
layout(set = 0, binding = 2) uniform sampler2D sceneDepth;
layout(set = 0, binding = 3) uniform sampler2D normalRoughness;
layout(set = 0, binding = 4) uniform sampler2D albedoMetallic;
layout(set = 0, binding = 5) uniform samplerCube prefilteredEnvironment;
layout(set = 0, binding = 6) uniform sampler2D brdfIntegrationLut;
layout(set = 0, binding = 8) uniform sampler2D previousSsgiHistory;
layout(set = 0, binding = 9) uniform sampler2D previousSceneDepth;
layout(set = 0, binding = 10) uniform sampler2D previousNormalRoughness;

const float PI = 3.14159265359;
const int SAMPLE_COUNT = 12;
const float GOLDEN_ANGLE = 2.39996323;

vec3 reconstructWorldPosition(vec2 sceneUv, float depth) {
  vec2 ndc = sceneUv * 2.0 - 1.0;
  vec4 world = ss.inverseViewProjection * vec4(ndc, depth, 1.0);
  return world.xyz / max(abs(world.w), 1.0e-6) * sign(world.w);
}

bool insideViewport(vec2 sceneUv) {
  vec2 local = (sceneUv - ss.viewportUvTransform.xy) /
               max(ss.viewportUvTransform.zw, vec2(1.0e-6));
  return all(greaterThanEqual(local, vec2(0.001))) &&
         all(lessThanEqual(local, vec2(0.999)));
}

bool segmentVisible(vec3 origin, vec3 target, vec2 originUv, vec2 targetUv) {
  vec3 segment = target - origin;
  float segmentLengthSquared = max(dot(segment, segment), 1.0e-5);
  for (int checkIndex = 0; checkIndex < 3; ++checkIndex) {
    float t = (float(checkIndex) + 1.0) / 4.0;
    vec2 checkUv = mix(originUv, targetUv, t);
    float blockerDepth = texture(sceneDepth, checkUv).r;
    if (blockerDepth >= 0.999999) continue;
    vec3 blockerPosition = reconstructWorldPosition(checkUv, blockerDepth);
    float closestT = dot(blockerPosition - origin, segment) / segmentLengthSquared;
    if (closestT > 0.04 && closestT < 0.96) {
      vec3 closestPoint = origin + segment * closestT;
      float tolerance = max(0.045, length(segment) * 0.025);
      if (length(blockerPosition - closestPoint) < tolerance) return false;
    }
  }
  return true;
}

void main() {
  if (ss.traceParameters.w <= 0.0) {
    outIndirectDiffuse = vec4(0.0);
    return;
  }
  vec2 sceneUv = ss.viewportUvTransform.xy + uv * ss.viewportUvTransform.zw;
  float depth = texture(sceneDepth, sceneUv).r;
  if (depth >= 0.999999) {
    outIndirectDiffuse = vec4(0.0);
    return;
  }

  vec3 worldPosition = reconstructWorldPosition(sceneUv, depth);
  vec4 normalData = texture(normalRoughness, sceneUv);
  vec3 normal = normalize(normalData.xyz);
  vec4 material = texture(albedoMetallic, sceneUv);
  vec3 receiverAlbedo = max(material.rgb, vec3(0.0));
  float receiverMetallic = clamp(material.a, 0.0, 1.0);
  if (receiverMetallic >= 0.98) {
    outIndirectDiffuse = vec4(0.0);
    return;
  }

  float radiusPixels = clamp(ss.traceParameters.z, 8.0, 128.0);
  vec2 pixelRadius = radiusPixels * ss.screenInfo.zw;
  vec3 accumulatedRadiance = vec3(0.0);
  float accumulatedWeight = 0.0;

  // Deterministic Vogel-disk taps avoid per-frame random noise and provide a
  // stable low-cost one-bounce estimate. Visibility checks reject major leaks.
  for (int tap = 0; tap < SAMPLE_COUNT; ++tap) {
    float radial = sqrt((float(tap) + 0.5) / float(SAMPLE_COUNT));
    float frameRotation = ss.frameInfo.x * 0.61803398875 * 6.28318530718;
    float angle = float(tap) * GOLDEN_ANGLE + frameRotation;
    vec2 disk = vec2(cos(angle), sin(angle)) * radial;
    vec2 sampleUv = sceneUv + disk * pixelRadius;
    if (!insideViewport(sampleUv)) continue;

    float sampleDepth = texture(sceneDepth, sampleUv).r;
    if (sampleDepth >= 0.999999) continue;
    vec3 samplePosition = reconstructWorldPosition(sampleUv, sampleDepth);
    vec3 toSample = samplePosition - worldPosition;
    float distanceSquared = dot(toSample, toSample);
    if (distanceSquared < 0.08 || distanceSquared > 64.0) continue;
    float distanceToSample = sqrt(distanceSquared);
    vec3 directionToSample = toSample / distanceToSample;

    vec3 sampleNormal = normalize(texture(normalRoughness, sampleUv).xyz);
    float receiverCosine = max(dot(normal, directionToSample), 0.0);
    float sourceCosine = max(dot(sampleNormal, -directionToSample), 0.0);
    if (receiverCosine <= 0.0 || sourceCosine <= 0.0) continue;
    if (!segmentVisible(worldPosition, samplePosition, sceneUv, sampleUv)) continue;

    vec4 sourceMaterial = texture(albedoMetallic, sampleUv);
    float sourceDiffuseFraction = 1.0 - clamp(sourceMaterial.a, 0.0, 1.0);
    vec3 sourceRadiance = max(texture(hdrScene, sampleUv).rgb, vec3(0.0));
    sourceRadiance = min(sourceRadiance, vec3(32.0));
    // The sampled HDR already contains the source surface's albedo and lighting.
    // Use metallicity only to reject specular-dominated source pixels; multiplying
    // by source albedo again would darken the same BRDF response twice.
    vec3 outgoingDiffuse = sourceRadiance * sourceDiffuseFraction;

    float geometryWeight = receiverCosine * sourceCosine /
                           (distanceSquared + 0.35);
    accumulatedRadiance += outgoingDiffuse * geometryWeight;
    accumulatedWeight += geometryWeight;
  }

  vec3 irradiance = accumulatedWeight > 1.0e-5
    ? accumulatedRadiance / accumulatedWeight : vec3(0.0);
  vec3 receiverDiffuse = receiverAlbedo * (1.0 - receiverMetallic) / PI;
  vec3 indirect = irradiance * receiverDiffuse * clamp(ss.traceParameters.w, 0.0, 2.0);

  // Reproject this world-space surface into the previous camera frame. History
  // is accepted only when the previous depth and world normal still describe
  // the same surface, rejecting disocclusions and most moving-object ghosts.
  if (ss.temporalSettings.x > 0.5) {
    vec4 previousClip = ss.previousViewProjection * vec4(worldPosition, 1.0);
    if (previousClip.w > 1.0e-5) {
      vec3 previousNdc = previousClip.xyz / previousClip.w;
      vec2 previousUv = previousNdc.xy * 0.5 + 0.5;
      vec2 previousLocal = (previousUv - ss.previousViewportUvTransform.xy) /
                           max(ss.previousViewportUvTransform.zw, vec2(1.0e-6));
      bool insidePreviousViewport =
        all(greaterThanEqual(previousLocal, vec2(0.001))) &&
        all(lessThanEqual(previousLocal, vec2(0.999)));
      if (insidePreviousViewport && previousNdc.z >= 0.0 && previousNdc.z <= 1.0) {
        float previousDepth = texture(previousSceneDepth, previousUv).r;
        vec3 previousNormal = normalize(texture(previousNormalRoughness, previousUv).xyz);
        float predictedDepth = previousNdc.z;
        float depthTolerance = max(ss.temporalSettings.z,
                                   abs(predictedDepth) * 0.004);
        float normalAgreement = dot(normal, previousNormal);
        bool sameSurface = previousDepth < 0.999999 &&
          abs(previousDepth - predictedDepth) <= depthTolerance &&
          normalAgreement >= ss.temporalSettings.w;
        if (sameSurface) {
          vec3 history = max(texture(previousSsgiHistory, previousUv).rgb, vec3(0.0));
          vec3 clampRadius = max(indirect * 1.5, vec3(0.18));
          history = clamp(history, max(indirect - clampRadius, vec3(0.0)),
                          indirect + clampRadius);
          float historyWeight = clamp(ss.temporalSettings.y, 0.0, 0.95);
          if (accumulatedWeight <= 1.0e-5) historyWeight *= 0.25;
          indirect = mix(indirect, history, historyWeight);
        }
      }
    }
  }

  outIndirectDiffuse = vec4(min(max(indirect, vec3(0.0)), vec3(8.0)), 1.0);
}
