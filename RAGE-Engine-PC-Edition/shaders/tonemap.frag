#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;
layout(set = 0, binding = 0) uniform sampler2D hdrScene;
layout(set = 0, binding = 1) uniform sampler2D ssrReflectionDelta;
layout(set = 0, binding = 2) uniform sampler2D ssgiIndirectDiffuse;
layout(set = 0, binding = 3) uniform sampler2D sceneDepth;
layout(set = 0, binding = 4) uniform sampler2D sceneNormal;

layout(push_constant) uniform ToneMapSettings {
  int swapchainIsSrgb;
  float exposureMultiplier;
  float ssgiStrength;
  float ssrStrength;
  // xy = normalized origin of the editor viewport inside the full HDR target;
  // zw = normalized size of that viewport.
  vec4 viewportUvTransform;
} settings;

vec4 bilateralUpsample(sampler2D lowResolution, vec2 sceneUv,
                            float centerDepth, vec3 centerNormal) {
  ivec2 resolution = textureSize(lowResolution, 0);
  vec2 pixelPosition = sceneUv * vec2(resolution) - 0.5;
  ivec2 basePixel = ivec2(floor(pixelPosition));
  vec2 fraction = fract(pixelPosition);
  vec4 accumulated = vec4(0.0);
  float totalWeight = 0.0;

  float depthScale = max(0.00025, centerDepth * 0.0025);
  const float normalExponent = 24.0;
  for (int y = 0; y < 2; ++y) {
    for (int x = 0; x < 2; ++x) {
      ivec2 pixel = clamp(basePixel + ivec2(x, y), ivec2(0), resolution - 1);
      vec2 tapUv = (vec2(pixel) + 0.5) / vec2(resolution);
      float tapDepth = texture(sceneDepth, tapUv).r;
      vec3 tapNormal = normalize(texture(sceneNormal, tapUv).xyz);

      float spatialX = x == 0 ? 1.0 - fraction.x : fraction.x;
      float spatialY = y == 0 ? 1.0 - fraction.y : fraction.y;
      float spatialWeight = spatialX * spatialY;
      float depthWeight = exp(-abs(tapDepth - centerDepth) / depthScale);
      float normalWeight = pow(max(dot(centerNormal, tapNormal), 0.0), normalExponent);
      float weight = spatialWeight * depthWeight * normalWeight;
      accumulated += texelFetch(lowResolution, pixel, 0) * weight;
      totalWeight += weight;
    }
  }

  if (totalWeight <= 1.0e-5) return texture(lowResolution, sceneUv);
  return accumulated / totalWeight;
}

vec3 acesFitted(vec3 color) {
  const float a = 2.51;
  const float b = 0.03;
  const float c = 2.43;
  const float d = 0.59;
  const float e = 0.14;
  return clamp((color * (a * color + b)) /
               (color * (c * color + d) + e), 0.0, 1.0);
}

void main() {
  vec2 sceneUv = settings.viewportUvTransform.xy +
                 uv * settings.viewportUvTransform.zw;
  vec3 baseHdr = texture(hdrScene, sceneUv).rgb;
  float centerDepth = texture(sceneDepth, sceneUv).r;
  vec3 centerNormal = normalize(texture(sceneNormal, sceneUv).xyz);
  vec4 ssr = vec4(0.0);
  vec3 ssgi = vec3(0.0);
  if (centerDepth < 0.999999 && dot(centerNormal, centerNormal) > 1.0e-5) {
    ssr = bilateralUpsample(ssrReflectionDelta, sceneUv, centerDepth, centerNormal);
    ssgi = bilateralUpsample(ssgiIndirectDiffuse, sceneUv, centerDepth, centerNormal).rgb;
  }
  vec3 hdr = baseHdr + ssgi * max(settings.ssgiStrength, 0.0) +
             ssr.rgb * clamp(ssr.a, 0.0, 1.0) * max(settings.ssrStrength, 0.0);
  hdr = max(hdr * max(settings.exposureMultiplier, 0.0), vec3(0.0));
  vec3 mapped = acesFitted(hdr);
  // sRGB swapchain images perform the linear-to-sRGB conversion in hardware.
  if (settings.swapchainIsSrgb == 0) {
    mapped = pow(mapped, vec3(1.0 / 2.2));
  }
  outColor = vec4(mapped, 1.0);
}
