#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;
layout(set = 0, binding = 0, std140) uniform SkyLightingData {
  mat4 model;
  vec4 baseColor;
  vec4 materialParams;
  vec4 emissiveData;
  vec4 lightDirectionIntensity;
  vec4 lightColor;
  vec4 cameraPosition;
  vec4 skyPalette0;
  mat4 unusedLightViewProjection[4];
  vec4 skyPalette1;
  vec4 skyPalette2;
  vec4 skyPalette3;
  vec4 skyPalette4;
  vec4 skyPalette5;
  vec4 skyPaletteMode;
} lightData;
layout(set = 0, binding = 7) uniform samplerCube environmentMap;

layout(push_constant) uniform SkyPushConstants {
  mat4 inverseViewProjection;
  vec4 cloudSettings; // enabled, coverage, density, base altitude
  vec4 cloudMotion;   // thickness, wind x, wind z, detail scale
  vec4 cloudLighting; // view steps, light steps, silver lining, time
  vec4 cloudExtra; // ambient multiplier
} sky;

float hash31(vec3 p) {
  p = fract(p * 0.1031);
  p += dot(p, p.yxz + 33.33);
  return fract((p.x + p.y) * p.z);
}

float noise3(vec3 p) {
  vec3 i = floor(p);
  vec3 f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  float n000 = hash31(i + vec3(0,0,0));
  float n100 = hash31(i + vec3(1,0,0));
  float n010 = hash31(i + vec3(0,1,0));
  float n110 = hash31(i + vec3(1,1,0));
  float n001 = hash31(i + vec3(0,0,1));
  float n101 = hash31(i + vec3(1,0,1));
  float n011 = hash31(i + vec3(0,1,1));
  float n111 = hash31(i + vec3(1,1,1));
  return mix(
    mix(mix(n000,n100,f.x),mix(n010,n110,f.x),f.y),
    mix(mix(n001,n101,f.x),mix(n011,n111,f.x),f.y),f.z);
}


// The sky colors are authored in display sRGB. Undo the display transfer function
// and the ACES curve so the requested swatches survive the HDR tone-map pass.
float srgbToLinearChannel(float value) {
  return value <= 0.04045
    ? value / 12.92
    : pow((value + 0.055) / 1.055, 2.4);
}

float inverseAcesFittedChannel(float mapped) {
  const float a = 2.51;
  const float b = 0.03;
  const float c = 2.43;
  const float d = 0.59;
  const float e = 0.14;
  float target = clamp(mapped, 0.0, 0.9999);
  float quadratic = target * c - a;
  float linear = target * d - b;
  float constant = target * e;
  float discriminant = max(linear * linear - 4.0 * quadratic * constant, 0.0);
  float positiveRoot = (-linear - sqrt(discriminant)) / (2.0 * quadratic);
  return max(positiveRoot, 0.0);
}

vec3 srgbToLinearColor(vec3 v) {
  return vec3(srgbToLinearChannel(v.r), srgbToLinearChannel(v.g), srgbToLinearChannel(v.b));
}
float linearToSrgbChannel(float v) {
  v = max(v, 0.0);
  return v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1.0 / 2.4) - 0.055;
}
vec3 linearToSrgbColor(vec3 v) {
  return vec3(linearToSrgbChannel(v.r), linearToSrgbChannel(v.g), linearToSrgbChannel(v.b));
}
vec3 interpolateSkySwatches(vec3 a, vec3 b, float t) {
  return linearToSrgbColor(mix(srgbToLinearColor(a), srgbToLinearColor(b), t));
}
vec3 timeOfDaySkySwatch(float hour) {
  float t = clamp(hour, 5.5, 18.5);
  if (t < 7.5) return interpolateSkySwatches(lightData.skyPalette0.rgb, lightData.skyPalette1.rgb, smoothstep(5.5, 7.5, t));
  if (t < 9.5) return interpolateSkySwatches(lightData.skyPalette1.rgb, lightData.skyPalette2.rgb, smoothstep(7.5, 9.5, t));
  if (t < 12.0) return interpolateSkySwatches(lightData.skyPalette2.rgb, lightData.skyPalette3.rgb, smoothstep(9.5, 12.0, t));
  if (t < 15.0) return interpolateSkySwatches(lightData.skyPalette3.rgb, lightData.skyPalette4.rgb, smoothstep(12.0, 15.0, t));
  return interpolateSkySwatches(lightData.skyPalette4.rgb, lightData.skyPalette5.rgb, smoothstep(15.0, 18.5, t));
}
vec3 evaluateSkyGradient(vec3 direction, vec3 atmosphereRadiance) {
  const vec3 nightSrgb = vec3(0.018, 0.030, 0.064);
  const vec3 twilightSrgb = vec3(0.98, 0.56, 0.39);
  const vec3 aerosolHazeSrgb = vec3(0.67, 0.74, 0.80);
  float solarHour = mod(lightData.materialParams.w, 24.0);
  vec3 zenithSrgb = lightData.skyPaletteMode.x > 0.5
    ? timeOfDaySkySwatch(solarHour) : lightData.baseColor.rgb;
  vec3 horizonSrgb = lightData.emissiveData.rgb;

  // Supplied by NOAA's equation-of-time/declination/hour-angle calculation,
  // so sunrise and sunset move with latitude, longitude and day of year.
  float solarElevationSin = sin(lightData.skyPaletteMode.y);
  float daylight = smoothstep(-0.035, 0.105, solarElevationSin);
  float twilight = 1.0 - smoothstep(0.025, 0.28, abs(solarElevationSin));
  zenithSrgb = mix(nightSrgb, zenithSrgb, daylight);
  horizonSrgb = mix(nightSrgb, horizonSrgb, daylight);
  zenithSrgb = mix(zenithSrgb, twilightSrgb, twilight * 0.16);
  horizonSrgb = mix(horizonSrgb, twilightSrgb, twilight * 0.55);

  // Less molecular air at altitude makes the upper sky progressively darker.
  float thinAir = smoothstep(1500.0, 30000.0, max(lightData.materialParams.z, 0.0));
  zenithSrgb = mix(zenithSrgb, nightSrgb, thinAir * 0.92);
  horizonSrgb = mix(horizonSrgb, nightSrgb, thinAir * 0.72);

  // Humidity modulates aerosol haze through hygroscopic particle growth.
  float humidity = clamp(lightData.materialParams.x, 0.0, 1.0);
  float aerosol = clamp(lightData.materialParams.y, 0.0, 1.0);
  float haze = clamp(aerosol * (0.65 + 0.70 * humidity), 0.0, 1.0);
  zenithSrgb = mix(zenithSrgb, aerosolHazeSrgb, haze * 0.38);
  horizonSrgb = mix(horizonSrgb, vec3(0.92, 0.95, 0.98), haze * 0.30);

  float zenithAmount = pow(clamp(direction.y, 0.0, 1.0), 0.80);
  vec3 displaySrgb = mix(horizonSrgb, zenithSrgb, zenithAmount);
  vec3 displayLinear = srgbToLinearColor(displaySrgb);
  vec3 gradientRadiance = vec3(
    inverseAcesFittedChannel(displayLinear.r),
    inverseAcesFittedChannel(displayLinear.g),
    inverseAcesFittedChannel(displayLinear.b));
  float skyBlend = smoothstep(-0.035, 0.0, direction.y);
  return mix(atmosphereRadiance, gradientRadiance, skyBlend);
}

float cloudHeightProfile(float h) {
  float base = smoothstep(0.015, 0.19, h);
  float top = 1.0 - smoothstep(0.70, 1.0, h);
  // Flatter cloud bases and softer, cauliflower-like tops.
  float topBulge = 0.78 + 0.22 * smoothstep(0.34, 0.88, h);
  return clamp(base * top * topBulge, 0.0, 1.0);
}

float cloudDensityAt(vec3 worldPosition, float timeSeconds, bool useDetail) {
  float baseAltitude = sky.cloudSettings.w;
  float thickness = max(sky.cloudMotion.x, 1.0);
  float h = (worldPosition.y - baseAltitude) / thickness;
  if (h <= 0.0 || h >= 1.0) return 0.0;

  vec2 wind = sky.cloudMotion.yz * timeSeconds * 0.00065;
  vec3 q = vec3(worldPosition.xz * 0.0011 + wind, h);
  float detailScale = max(sky.cloudMotion.w, 0.2);

  // Two-scale 3D value noise gives broad billows with affordable fine erosion.
  float lowFrequency = noise3(q * vec3(3.2,2.5,3.2) + vec3(7.5,1.2,4.8));
  float billow = noise3(q * vec3(8.0,5.4,8.0) + vec3(0.1,3.3,1.4));
  float shape = billow * 0.70 + lowFrequency * 0.30;

  float coverage = clamp(sky.cloudSettings.y, 0.0, 1.0);
  float threshold = mix(0.77, 0.28, coverage);
  float broadShape = smoothstep(threshold - 0.12, threshold + 0.12, shape);
  if (broadShape <= 0.001) return 0.0;

  float carved = broadShape;
  if (useDetail) {
    vec3 detailPosition = q * vec3(26.0,15.0,26.0) * detailScale;
    float fineNoise = noise3(detailPosition);
    float edgeNoise = noise3(detailPosition * 0.56 + vec3(4.7,2.2,8.3));
    float erosion = (1.0 - fineNoise) * 0.12 + edgeNoise * 0.09;
    carved = smoothstep(0.06, 0.88, broadShape - erosion);
  }
  float vertical = cloudHeightProfile(h);
  return clamp(carved * vertical * sky.cloudSettings.z, 0.0, 2.0);
}

bool cloudLayerInterval(vec3 origin, vec3 direction, out float tStart, out float tEnd) {
  float baseAltitude = sky.cloudSettings.w;
  float topAltitude = baseAltitude + max(sky.cloudMotion.x, 1.0);
  if (abs(direction.y) < 0.001) {
    if (origin.y < baseAltitude || origin.y > topAltitude) return false;
    tStart = 0.0;
    tEnd = 4200.0;
    return true;
  }
  float first = (baseAltitude - origin.y) / direction.y;
  float second = (topAltitude - origin.y) / direction.y;
  tStart = max(min(first, second), 0.0);
  tEnd = min(max(first, second), 4200.0);
  return tEnd > tStart + 0.01;
}

vec3 integrateVolumetricCloud(vec3 origin, vec3 rayDirection,
                              vec3 backgroundRadiance, vec3 ambientSkyRadiance,
                              vec3 sunDirection, vec3 sunColor) {
  if (sky.cloudSettings.x < 0.5 || sky.cloudSettings.y < 0.005 ||
      sky.cloudSettings.z < 0.01) return backgroundRadiance;

  float startDistance = 0.0;
  float endDistance = 0.0;
  if (!cloudLayerInterval(origin, rayDirection, startDistance, endDistance)) return backgroundRadiance;

  int viewSteps = clamp(int(sky.cloudLighting.x + 0.5), 12, 56);
  int lightSteps = clamp(int(sky.cloudLighting.y + 0.5), 1, 6);
  float stepLength = (endDistance - startDistance) / float(viewSteps);
  float jitter = hash31(vec3(gl_FragCoord.xy, mod(sky.cloudLighting.w, 4096.0)));
  float t = startDistance + stepLength * jitter;
  float transmittance = 1.0;
  vec3 cloudRadiance = vec3(0.0);
  float sunCosine = clamp(dot(rayDirection, sunDirection), -1.0, 1.0);
  float phase = 0.65 + 0.35 * pow(max(sunCosine, 0.0), 5.0);
  float ambientScale = max(sky.cloudExtra.x, 0.0);

  for (int i=0; i<56; ++i) {
    if (i >= viewSteps || t > endDistance || transmittance < 0.015) break;
    vec3 samplePosition = origin + rayDirection * t;
    float density = cloudDensityAt(samplePosition, sky.cloudLighting.w, true);
    if (density > 0.004) {
      // Sun-cone integration: opacity accumulated along the same 3D field
      // produces internal self-shadowing and a soft, volumetric terminator.
      float sunOpticalDepth = 0.0;
      float sunDistance = max(sky.cloudMotion.x * 2.8, 80.0);
      float sunStep = sunDistance / float(lightSteps);
      for (int j=0; j<6; ++j) {
        if (j >= lightSteps) break;
        vec3 lightPosition = samplePosition + sunDirection * (sunStep * (float(j) + 0.55));
        float lightDensity = cloudDensityAt(lightPosition, sky.cloudLighting.w, false);
        sunOpticalDepth += lightDensity * sunStep * 0.0037;
        if (sunOpticalDepth > 7.0) break;
      }
      float directTransmission = exp(-min(sunOpticalDepth, 10.0));
      float edge = 1.0 - smoothstep(0.08, 0.88, density);
      float silver = pow(max(sunCosine, 0.0), 8.0) * edge * ambientScale;
      float powder = 1.0 - exp(-density * 2.2);
      float height = clamp((samplePosition.y - sky.cloudSettings.w) /
                           max(sky.cloudMotion.x, 1.0), 0.0, 1.0);
      vec3 ambient = ambientSkyRadiance * mix(0.34, 0.82, height) * ambientScale;
      vec3 direct = sunColor * (directTransmission * phase * 1.65 +
                                 silver * max(sky.cloudLighting.z,0.0) * 1.8 +
                                 powder * 0.16);
      vec3 cloudColor = ambient + direct;
      float extinction = density * 0.030;
      float alpha = 1.0 - exp(-extinction * stepLength);
      cloudRadiance += transmittance * alpha * cloudColor;
      transmittance *= (1.0 - alpha);
    }
    t += stepLength;
  }
  return max(backgroundRadiance * transmittance + cloudRadiance, vec3(0.0));
}

void main() {
  const vec2 ndc = uv * 2.0 - 1.0;
  vec4 farPoint = sky.inverseViewProjection * vec4(ndc, 1.0, 1.0);
  const float farW = abs(farPoint.w) < 1.0e-6
    ? (farPoint.w < 0.0 ? -1.0e-6 : 1.0e-6) : farPoint.w;
  const vec3 cameraPosition = lightData.cameraPosition.xyz;
  const vec3 rayDirection = normalize(farPoint.xyz / farW - cameraPosition);
  const vec3 atmosphereRadiance = max(
    textureLod(environmentMap, rayDirection, 0.0).rgb, vec3(0.0));
  const vec3 backgroundRadiance = evaluateSkyGradient(rayDirection, atmosphereRadiance);
  const vec3 sunDirection = normalize(-lightData.lightDirectionIntensity.xyz);
  const vec3 sunColor = max(lightData.lightColor.rgb, vec3(0.0)) *
                       max(lightData.lightDirectionIntensity.w, 0.0);
  const vec3 radiance = integrateVolumetricCloud(
    cameraPosition, rayDirection, backgroundRadiance, atmosphereRadiance,
    sunDirection, sunColor);
  outColor = vec4(radiance, 1.0);
}
