package com.example.engine3d

object RageShaders {

    const val QUAD_VERTEX = """#version 300 es
layout(location = 0) in vec2 aPosition;
layout(location = 1) in vec2 aTexCoord;
out vec2 vUv;
void main() {
    vUv = aTexCoord;
    gl_Position = vec4(aPosition, 0.0, 1.0);
}
"""

    // Shared GLSL snippet for Hillaire-inspired Rayleigh + Mie sky scattering + night stars & lunar halo
    private const val HILLAIRE_ATMOSPHERE_GLSL = """
float skyHash31(vec3 p) {
    p = fract(p * vec3(443.8975, 397.2973, 491.1871));
    p += dot(p, p.yxz + 19.19);
    return fract((p.x + p.y) * p.z);
}

vec3 evalStarfieldAndMoon(vec3 rayDir, vec3 sunDir, float nightFactor, float storm, float nightAmbience) {
    if (nightFactor <= 0.01 || rayDir.y < -0.02) return vec3(0.0);
    float vis = nightFactor * (1.0 - storm * 0.90) * smoothstep(-0.02, 0.16, rayDir.y);
    // Crisp multi-scale procedural starfield
    vec3 cellA = floor(rayDir * 290.0);
    vec3 fA = fract(rayDir * 290.0) - 0.5;
    float hA = skyHash31(cellA);
    float starA = step(0.991, hA) * smoothstep(0.32, 0.04, length(fA));

    vec3 cellB = floor(rayDir * 165.0 + 17.3);
    vec3 fB = fract(rayDir * 165.0 + 17.3) - 0.5;
    float hB = skyHash31(cellB);
    float starB = step(0.9965, hB) * smoothstep(0.38, 0.03, length(fB)) * 1.45;

    vec3 starTint = mix(vec3(0.76, 0.85, 1.0), vec3(1.0, 0.92, 0.80), fract(hA * 13.7 + hB * 7.1));
    vec3 stars = starTint * (starA * 0.85 + starB * 1.35) * (0.45 + 0.85 * nightAmbience);

    // Subtle cool moon disc + soft atmospheric halo opposite sun when sun is below horizon
    vec3 moonDir = normalize(vec3(-sunDir.x, max(-sunDir.y, 0.24), -sunDir.z));
    float muMoon = clamp(dot(rayDir, moonDir), -1.0, 1.0);
    float moonDisc = smoothstep(0.9992, 0.99955, muMoon) * 2.2;
    float moonHalo = pow(max(muMoon, 0.0001), 42.0) * 0.22;
    vec3 moon = vec3(0.70, 0.82, 1.0) * (moonDisc + moonHalo) * (0.55 + 0.45 * nightAmbience);

    return (stars + moon) * vis;
}

vec3 evalHillaireSky(
    vec3 rayDir,
    vec3 sunDir,
    vec3 sunColor,
    vec3 skyTop,
    vec3 skyHorizon,
    float rayleighScale,
    float mieScale,
    float storm,
    float lightning,
    float nightAmbience,
    float sunCoronaScale
) {
    float mu = clamp(dot(rayDir, sunDir), -1.0, 1.0);
    float elevation = clamp(rayDir.y, -0.15, 1.0);
    float zenith = clamp(max(rayDir.y, 0.0), 0.0, 1.0);
    float horizonFactor = pow(1.0 - zenith, 3.2);
    float nightFactor = clamp(smoothstep(0.14, -0.08, sunDir.y), 0.0, 1.0);

    // Rayleigh phase & optical thickness
    float rayleighPhase = 0.0596831 * (1.0 + mu * mu);
    vec3 betaR = vec3(0.32, 0.58, 1.0) * max(rayleighScale, 0.05);
    vec3 rayleighGrad = mix(skyTop, skyHorizon, pow(max(1.0 - zenith, 0.0001), 0.72));
    vec3 rayleighScatter = rayleighGrad * (0.85 + 0.35 * rayleighPhase) * mix(vec3(1.0), betaR + 0.45, 0.32);

    // Horizon air-mass warming (Hillaire ozone/sun elevation scatter)
    float sunElev = clamp(sunDir.y, -0.25, 1.0);
    float sunsetWarmth = exp(-abs(sunElev - 0.08) * 5.2) * pow(max(mu * 0.5 + 0.5, 0.0001), 1.6);
    vec3 scatterTint = mix(rayleighScatter, rayleighScatter * vec3(1.22, 0.91, 0.70) + skyHorizon * 0.28, sunsetWarmth * 0.58);

    // Deepen night sky dome naturally while keeping gentle horizon scatter
    scatterTint *= mix(1.0, clamp(0.18 + 0.34 * nightAmbience, 0.14, 0.85), nightFactor);

    // Mie forward scattering (Henyey-Greenstein g = 0.78) + rich solar corona
    float gMie = 0.78;
    float g2 = gMie * gMie;
    float mieDenom = max(0.0015, 1.0 + g2 - 2.0 * gMie * mu);
    float miePhase = (1.0 - g2) / (12.5663706 * pow(mieDenom, 1.5));
    float mieHorizon = (0.35 + 0.65 * horizonFactor) * max(mieScale, 0.0) * (1.0 - nightFactor * 0.88);
    vec3 mieScatter = sunColor * miePhase * 0.24 * mieHorizon;

    // Crisp sun disc + dual-lobe Mie corona
    float sunDayVis = (1.0 - storm * 0.82) * (1.0 - nightFactor * 0.96);
    float sunDisc = smoothstep(0.99935, 0.99975, mu) * 7.2 * sunDayVis;
    float sunCorona = (pow(max(mu, 0.0001), 36.0) * 0.28 + pow(max(mu, 0.0001), 150.0) * 0.68)
                    * (0.5 + 0.5 * mieScale) * max(sunCoronaScale, 0.0) * sunDayVis;
    vec3 groundBounce = mix(skyHorizon * mix(0.48, 0.12, nightFactor), vec3(0.02, 0.025, 0.035), clamp(-elevation * 4.5, 0.0, 1.0));

    vec3 starsAndMoon = evalStarfieldAndMoon(rayDir, sunDir, nightFactor, storm, nightAmbience);
    vec3 sky = rayDir.y >= -0.02
        ? (scatterTint + mieScatter + sunColor * (sunDisc + sunCorona) + starsAndMoon)
        : mix(scatterTint + mieScatter, groundBounce, smoothstep(-0.02, -0.18, rayDir.y));

    // Storm darkening & intra-cloud lightning glow
    sky = mix(sky, sky * vec3(0.45, 0.49, 0.58), storm * 0.55);
    sky += vec3(0.62, 0.76, 1.0) * lightning * (0.28 + 0.22 * horizonFactor);
    return max(sky, vec3(0.0));
}
"""

    const val NUBIS_CLOUD_FRAGMENT = """#version 300 es
precision highp float;
precision highp sampler3D;
#define BLUE_NOISE_SIZE 64.0
#define PLANET_RADIUS 850.0

uniform mat4 uInvViewProj;
uniform vec3 uCameraPosition;
uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uSkyTop;
uniform vec3 uSkyHorizon;
uniform vec3 uCloudTint;
uniform float uTime;
uniform float uCloudSeed;
uniform float uCoverage;
uniform float uDensity;
uniform float uPrecipitation;
uniform float uWindX;
uniform float uWindZ;
uniform float uCloudBase;
uniform float uCloudTop;
uniform float uStorm;
uniform float uStormLightning;
uniform float uRayleighScale;
uniform float uMieScale;
uniform float uCloudSilverLining;
uniform float uSunCorona;
uniform float uNightAmbience;
uniform int uCloudType;
uniform int uSteps;
uniform int uLightSteps;
uniform int uGodRaysEnabled;
uniform int uFrameMod;
uniform int uCheckerboard;
uniform float uNoiseReady;
uniform float uVoxelReady;
uniform sampler3D uShapeTexture;
uniform sampler3D uDetailTexture;
uniform sampler2D uBlueNoise;
uniform sampler2D uWeatherMap;
uniform sampler2D uThermodynamicsMap;
uniform sampler3D uVoxelGrid;

in vec2 vUv;
out vec4 fragColor;

float hash31(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise2(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm2(vec2 p) {
    float v = 0.0;
    float amp = 0.5;
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 3; i++) {
        v += amp * noise2(p);
        p = rot * p * 2.04 + vec2(11.3, 7.1);
        amp *= 0.5;
    }
    return v;
}

float noise3(vec3 x) {
    vec3 i = floor(x);
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = hash31(i + vec3(0.0, 0.0, 0.0));
    float n100 = hash31(i + vec3(1.0, 0.0, 0.0));
    float n010 = hash31(i + vec3(0.0, 1.0, 0.0));
    float n110 = hash31(i + vec3(1.0, 1.0, 0.0));
    float n001 = hash31(i + vec3(0.0, 0.0, 1.0));
    float n101 = hash31(i + vec3(1.0, 0.0, 1.0));
    float n011 = hash31(i + vec3(0.0, 1.0, 1.0));
    float n111 = hash31(i + vec3(1.0, 1.0, 1.0));
    float x00 = mix(n000, n100, f.x);
    float x10 = mix(n010, n110, f.x);
    float x01 = mix(n001, n101, f.x);
    float x11 = mix(n011, n111, f.x);
    return mix(mix(x00, x10, f.y), mix(x01, x11, f.y), f.z);
}

vec4 sampleShape(vec3 q) {
    if (uNoiseReady > 0.5) return texture(uShapeTexture, fract(q));
    float n = noise3(q * 4.5);
    return vec4(n, noise3(q * 3.0), noise3(q * 6.0), noise3(q * 12.0));
}

vec3 sampleDetail(vec3 q) {
    if (uNoiseReady > 0.5) return texture(uDetailTexture, fract(q)).rgb;
    return vec3(noise3(q * 8.0), noise3(q * 15.0), noise3(q * 26.0));
}

// Fast 3D Curl Noise turbulence derived from hardware 3D detail volume
vec3 curlNoise(vec3 p) {
    vec3 a = sampleDetail(p) * 2.0 - 1.0;
    vec3 b = sampleDetail(p.yzx + vec3(0.37, 0.19, 0.53)) * 2.0 - 1.0;
    return cross(a, b);
}

float hgPhase(float cosTheta, float g) {
    float g2 = g * g;
    float denominator = max(0.001, 1.0 + g2 - 2.0 * g * cosTheta);
    return (1.0 - g2) / (12.5663706 * pow(denominator, 1.5));
}

float dualHG(float cosTheta, float eccentricityScale) {
    float gFwd = clamp(0.82 * eccentricityScale, 0.15, 0.90);
    float gBack = clamp(-0.36 * eccentricityScale, -0.55, -0.08);
    return mix(hgPhase(cosTheta, gFwd), hgPhase(cosTheta, gBack), 0.34);
}

// Intersect ray with sphere centered at (0, -PLANET_RADIUS, 0)
vec2 intersectSphere(vec3 ro, vec3 rd, float r) {
    vec3 center = vec3(0.0, -PLANET_RADIUS, 0.0);
    vec3 oc = ro - center;
    float b = dot(oc, rd);
    float c = dot(oc, oc) - r * r;
    float h = b * b - c;
    if (h < 0.0) return vec2(-1.0);
    float s = sqrt(h);
    return vec2(-b - s, -b + s);
}

float cloudHeightFraction(vec3 p) {
    vec3 center = vec3(0.0, -PLANET_RADIUS, 0.0);
    float alt = length(p - center) - PLANET_RADIUS;
    return clamp((alt - uCloudBase) / max(0.001, uCloudTop - uCloudBase), 0.0, 1.0);
}

vec2 weatherUvFromWorld(vec3 p, float h) {
    vec2 wind = vec2(uWindX, uWindZ);
    float altitudeParallax = (uCloudType == 2) ? 0.50 : (1.12 - h * 0.30);
    vec2 advect = wind * uTime * 0.0022 * altitudeParallax;
    // Broad world-space period (~357m) + subtle time-evolving bend so fronts sweep organically
    vec2 base = p.xz * 0.0028 + advect + vec2(0.5);
    float bend = sin(base.y * 6.28318 + uTime * 0.025) * 0.035;
    return fract(base + vec2(bend, -bend * 0.6));
}

vec4 sampleEvolvingWeather(vec3 p, float h, bool withLifecycle) {
    vec2 wind = vec2(uWindX, uWindZ);
    vec2 uvA = weatherUvFromWorld(p, h);
    float parallaxB = (uCloudType == 2) ? 0.34 : (0.76 - h * 0.20);
    vec2 rotXZ = vec2(p.x * 0.80 - p.z * 0.60, p.x * 0.60 + p.z * 0.80);
    vec2 uvB = fract(rotXZ * 0.0021 + wind * uTime * 0.0015 * parallaxB + vec2(uTime * 0.0016, -uTime * 0.0012) + vec2(0.31, 0.67));

    vec4 wA = texture(uWeatherMap, uvA);
    vec4 wB = texture(uWeatherMap, uvB);

    if (!withLifecycle) {
        return mix(wA, wB, 0.30);
    }

    // Real-time convective lifecycle: clouds smoothly condense, swell into towers, split, and dissolve over time
    vec2 lifeCoord = p.xz * 0.0095 + wind * uTime * 0.0028;
    float lifeA = fbm2(lifeCoord + vec2(uTime * 0.026, -uTime * 0.019));
    float lifeB = fbm2(rotXZ * 0.0065 - wind * uTime * 0.0018 + vec2(-uTime * 0.018, uTime * 0.024));
    vec4 blended = mix(wA, wB, clamp(0.22 + 0.44 * lifeA, 0.0, 1.0));

    // Modulate coverage & top-height dynamically so individual cloud banks evolve at different rhythms
    float covDelta = (lifeA - 0.50) * 0.36 + (lifeB - 0.50) * 0.24;
    blended.r = clamp(blended.r + covDelta * (0.45 + 0.55 * uCoverage), 0.0, 1.0);
    blended.g = clamp(mix(blended.g, lifeB, 0.26), 0.0, 1.0);
    blended.a = clamp(blended.a + (lifeB - 0.48) * 0.38, 0.08, 0.98);
    return blended;
}

vec4 sampleVoxelGrid(vec3 p, float h) {
    if (uVoxelReady < 0.5) return vec4(0.55, 0.0, 0.78, 0.5);
    vec2 wuv = weatherUvFromWorld(p, h);
    return texture(uVoxelGrid, vec3(wuv.x, clamp(h, 0.02, 0.98), wuv.y));
}

float remap(float v, float oldMin, float oldMax, float newMin, float newMax) {
    float t = clamp((v - oldMin) / max(oldMax - oldMin, 0.0001), 0.0, 1.0);
    return mix(newMin, newMax, t);
}

// Nubis Evolved vertical density profile by cloud type (0=Cumulus, 1=Stratus, 2=Cirrus, 3=Cumulonimbus)
float verticalDensityProfile(
    float h, float weatherType, float topScale, float anvilSpread,
    float buoyancy, float stability
) {
    // Moist, unstable air supports deeper towers; stable air favours a shallow layered deck.
    float stableLayerTop = mix(0.48, 0.68, stability);
    float stratus = smoothstep(0.025, 0.13, h) * (1.0 - smoothstep(stableLayerTop - 0.12, stableLayerTop + 0.08, h));
    float cumulusTop = mix(0.34, 0.86, topScale);
    cumulusTop = clamp(cumulusTop * mix(0.78, 1.16, buoyancy) * mix(1.04, 0.84, stability), 0.28, 0.96);
    float cumulus = smoothstep(0.02, 0.10, h) * (1.0 - smoothstep(cumulusTop - 0.22, cumulusTop + 0.03, h));
    float cbTowerTop = mix(0.84, 0.985, buoyancy);
    float cbTower = smoothstep(0.02, 0.09, h) * (1.0 - smoothstep(cbTowerTop - 0.10, cbTowerTop + 0.015, h));
    float cbAnvilBase = mix(0.76, 0.62, buoyancy);
    float cbAnvil = smoothstep(cbAnvilBase - 0.08, cbAnvilBase + 0.04, h) * (1.0 - smoothstep(0.91, 1.0, h)) * (1.05 + 0.25 * anvilSpread);
    float cumulonimbus = max(cbTower, cbAnvil);

    if (uCloudType == 2) {
        return smoothstep(0.24, 0.48, h) * (1.0 - smoothstep(0.84, 0.99, h));
    } else if (uCloudType == 1) {
        return stratus;
    } else if (uCloudType == 3) {
        return cumulonimbus;
    }
    // In Cumulus/Auto: seamlessly blend flat stratocumulus patches with asymmetric cumulus towers
    float blend1 = mix(stratus, cumulus, smoothstep(0.18, 0.62, weatherType));
    return mix(blend1, cumulonimbus, smoothstep(0.72, 0.98, weatherType));
}

float cloudDensity(
    vec3 p,
    float h,
    bool highDetail,
    out float detailCrease,
    out float voxelLightEnergy,
    out float localPrecip
) {
    vec4 weather = sampleEvolvingWeather(p, h, highDetail);
    float wCoverage = weather.r;
    float wType = weather.g;
    localPrecip = weather.b;
    float wTopScale = weather.a;
    vec4 thermo = texture(uThermodynamicsMap, weatherUvFromWorld(p, h));
    float humidity = thermo.r;
    float cape = thermo.g;
    float lift = thermo.b;
    float stability = thermo.a;

    vec4 voxel = sampleVoxelGrid(p, h);
    voxelLightEnergy = voxel.b;

    vec2 wind = vec2(uWindX, uWindZ);
    float windLen = length(wind);
    vec2 wDir = (windLen > 0.02) ? (wind / windLen) : vec2(0.92, 0.39);
    vec2 wPerp = vec2(-wDir.y, wDir.x);

    // Convective energy couples storm moisture to upper-cloud structure. This keeps
    // weak cumulus soft while giving moist cumulonimbus cores stronger rising plumes.
    float buoyantAir = smoothstep(0.22, 0.82, cape * 0.62 + lift * 0.38);
    float moistAir = smoothstep(0.24, 0.82, humidity);
    float unstableAir = 1.0 - smoothstep(0.28, 0.82, stability);
    float thermalWave = 0.5 + 0.5 * sin(dot(p.xz, wDir) * 0.0021 + uTime * (0.018 + windLen * 0.006) + wType * 6.28318);
    float thermalPulse = mix(0.78, 1.16, smoothstep(0.20, 0.90, thermalWave) * lift);
    float convectiveEnergy = smoothstep(0.14, 0.72, h)
                          * smoothstep(0.30, 0.76, wType)
                          * buoyantAir * moistAir * mix(0.28, 1.0, unstableAir)
                          * thermalPulse;

    // Anvil flare spreads tall, moisture-rich storm tops and breaks their silhouette.
    float anvilSpread = smoothstep(0.64, 0.88, h)
                      * smoothstep(0.66, 0.95, wType)
                      * mix(0.78, 1.22, smoothstep(0.08, 0.75, localPrecip));
    float vProf = verticalDensityProfile(h, wType, wTopScale, anvilSpread, buoyantAir, stability);
    float upperCirrusGate = (uCloudType == 0 && h > 0.72 && uCoverage > 0.12) ? 1.0 : 0.0;
    if ((vProf < 0.005 && upperCirrusGate < 0.5) || (wCoverage < 0.015 && uCoverage < 0.06 && upperCirrusGate < 0.5)) {
        detailCrease = 1.0;
        return 0.0;
    }

    float altSpeed = (uCloudType == 2) ? 0.46 : (1.10 - h * 0.28);
    float seedX = fract(uCloudSeed * 0.1031);
    float seedZ = fract(uCloudSeed * 0.11369);

    // Wind-aligned anisotropic coordinates + vertical wind shear lean (prevents upright spherical blobs)
    float along = dot(p.xz, wDir);
    float across = dot(p.xz, wPerp);
    float shearAmount = pow(h, 1.35) * (4.2 + 4.4 * min(windLen, 1.6));
    vec2 pShearedXZ = wDir * (along * 0.66 - shearAmount) + wPerp * (across * 1.18);

    vec3 qBase = vec3(pShearedXZ.x, p.y * 1.25, pShearedXZ.y) * 0.0175;
    qBase += vec3(seedX, 0.0, seedZ);
    qBase.xz += wind * uTime * 0.010 * altSpeed;

    // Real-time 3D flow domain warp: bends cloud cells into asymmetrical, evolving plumes over time
    float morphTime = uTime * 0.042;
    vec3 flowSamplePos = qBase * 0.48 + vec3(wDir.x * morphTime * 0.35, morphTime * 0.28, wDir.y * morphTime * 0.35);
    vec3 flowLow = sampleShape(flowSamplePos + vec3(0.31, 0.17, 0.63)).rgb * 2.0 - 1.0;
    vec3 flowHigh = sampleShape(flowSamplePos * 2.07 + vec3(0.73, 0.29, 0.11)).rgb * 2.0 - 1.0;
    // Two correlated flow scales create broad billow drift with smaller turbulent eddies.
    vec3 flowVec = mix(flowLow, flowHigh, 0.28);
    vec3 qWarped = qBase + flowVec * mix(0.24, 0.44, h) * (1.0 + convectiveEnergy * 0.32);
    // Upper storm flow shears the anvil edge instead of producing a perfectly flat cap.
    qWarped.xz += flowVec.xz * anvilSpread * 0.12;

    // 1) Large-scale Perlin-Worley billows. The low-frequency sample preserves
    // kilometre-scale cloud masses; the RGB Worley octaves carve cellular lobes.
    vec4 baseNoise = sampleShape(qWarped + vec3(0.5));
    vec4 macroNoise = sampleShape(qWarped * 0.54 + vec3(0.19, 0.61, 0.37));
    float worleyFbm = dot(baseNoise.gba, vec3(0.625, 0.25, 0.125));
    float perlinBillow = mix(baseNoise.r, macroNoise.r, 0.22);
    float perlinWorley = remap(perlinBillow, -(1.0 - worleyFbm) * 0.38, 0.98, 0.0, 1.0);

    // 2) Flattened stratified wave layer for crisp bases & undulating altocumulus/stratocumulus sheets
    vec3 qStrat = vec3(qBase.x * 0.52 + flowVec.x * 0.16, qBase.y * 1.90 + uTime * 0.008, qBase.z * 0.88 + flowVec.z * 0.16);
    vec4 stratSample = sampleShape(qStrat + vec3(0.23, 0.41, 0.79));
    float stratLayer = mix(stratSample.r, dot(stratSample.gb, vec2(0.68, 0.32)), 0.34);

    // Blend stratified sheets near base / stratus vs asymmetrical leaning towers in tall cumulus cores
    float towerWeight = smoothstep(0.16, 0.68, h)
                      * smoothstep(0.22, 0.78, wType)
                      * (0.78 + 0.22 * convectiveEnergy);
    float macroBillow = mix(mix(stratLayer, perlinBillow, 0.42), perlinWorley, towerWeight);
    // Convective crowns become vertically buoyant and irregular instead of forming
    // repeated spherical blobs. Moisture controls how strongly the cells grow upward.
    float buoyantCrests = pow(max(0.0, perlinWorley - 0.38), 1.18) * 1.52;
    macroBillow = mix(macroBillow, max(macroBillow, buoyantCrests), towerWeight * 0.30);

    // In Stratus mode (or stratus pockets), add rhythmic gravity-wave bands (photo 080031 / 080050)
    if (uCloudType == 1 || wType < 0.32) {
        float waveArg = along * 0.044 + sin(across * 0.024 + uTime * 0.032) * 1.65 - uTime * 0.038;
        float waveBand = 0.5 + 0.5 * sin(waveArg);
        float stratusMix = (uCloudType == 1) ? 0.36 : 0.18;
        macroBillow = mix(macroBillow, macroBillow * (0.72 + 0.46 * waveBand), stratusMix);
    }

    float condensationPotential = smoothstep(0.22, 0.82, humidity + wCoverage * 0.16 - stability * 0.08);
    float effCov = clamp(mix(wCoverage, uCoverage, 0.30) * mix(0.88, 1.08, condensationPotential), 0.0, 1.0);
    float baseShape = macroBillow * mix(0.86, 1.14, voxel.r) * mix(0.84, 1.08, moistAir);
    float anvilCovBoost = (uCloudType == 3 || wType > 0.72) ? anvilSpread * 0.18 : 0.0;
    // Fair-weather cumulus must leave genuine blue-sky gaps instead of turning
    // moderate coverage into a continuous white sheet. Stratiform decks keep
    // their wider, softer occupancy; storm cells sit between those two profiles.
    float sparseThreshold = (uCloudType == 0) ? 0.80 : ((uCloudType == 3) ? 0.76 : 0.66);
    float denseThreshold = (uCloudType == 0) ? 0.34 : ((uCloudType == 3) ? 0.30 : 0.18);
    float covThreshold = mix(sparseThreshold, denseThreshold, clamp(effCov + anvilCovBoost, 0.0, 1.0));
    float edgeIn = (uCloudType == 1) ? 0.16 : 0.12;
    float edgeOut = (uCloudType == 1) ? 0.19 : 0.14;
    float cloudWithCov = smoothstep(covThreshold - edgeIn, covThreshold + edgeOut, baseShape) * vProf;

    // 3) Dedicated Cirrus mode (curved wind-sheared ice filaments evolving over time)
    if (uCloudType == 2) {
        float arcBend = sin(across * 0.016 + uTime * 0.026) * 0.28 + (flowVec.x * 0.18);
        vec3 cirrusCoordA = vec3(
            along * 0.0046 + arcBend + uTime * 0.0045 + seedX,
            p.y * 0.018 + 0.32,
            across * 0.022 - uTime * 0.002 + seedZ
        );
        vec3 cirrusCoordB = vec3(
            along * 0.0085 - arcBend * 0.7 + uTime * 0.0062 + seedX + 0.37,
            p.y * 0.024 + 0.61,
            across * 0.036 + uTime * 0.003 + seedZ + 0.19
        );
        float sA = sampleShape(cirrusCoordA).r;
        float sB = sampleShape(cirrusCoordB).r;
        float wispsA = 1.0 - smoothstep(0.05, 0.24, abs(sA - 0.5));
        float wispsB = 1.0 - smoothstep(0.04, 0.20, abs(sB - 0.52));
        float streakField = wispsA * 0.62 + wispsB * 0.38;
        cloudWithCov = smoothstep(0.18, 0.70, streakField * 0.78 + stratLayer * 0.22) * vProf * mix(0.42, 1.0, effCov);
    } else if (uCloudType == 0 && h > 0.72 && uCoverage > 0.12) {
        // Multi-layer sky realism: delicate high-altitude cirrus veil above main cumulus deck (photos 163041, 162358)
        float upperMask = smoothstep(0.72, 0.84, h) * (1.0 - smoothstep(0.92, 0.99, h));
        if (upperMask > 0.01) {
            float arcBend = sin(across * 0.015 + uTime * 0.022) * 0.24 + flowVec.z * 0.14;
            vec3 veilCoord = vec3(along * 0.0042 + arcBend + uTime * 0.004 + seedX, 0.45, across * 0.019 + seedZ);
            float vStreak = 1.0 - smoothstep(0.06, 0.26, abs(sampleShape(veilCoord).r - 0.50));
            float veil = smoothstep(0.24, 0.74, vStreak * 0.72 + stratSample.r * 0.28) * upperMask * 0.34 * clamp(uCoverage * 1.15, 0.0, 1.0);
            cloudWithCov = max(cloudWithCov, veil);
        }
    }

    detailCrease = 0.85;
    if (highDetail && cloudWithCov > 0.006) {
        // 3D Curl Noise turbulence + continuous convective boiling & wind-sheared wisp erosion
        vec3 boilOffset = vec3(wDir.x * uTime * 0.014, uTime * 0.022, wDir.y * uTime * 0.014);
        vec3 curl = curlNoise(qWarped * 2.2 + boilOffset);

        // Cauliflower curl-detail for sunlit convective crowns
        vec3 detailCoord = qWarped * 2.55
                         + curl * (0.12 + 0.055 * voxel.a + 0.045 * convectiveEnergy)
                         + boilOffset * 0.85;
        vec3 detailNoise = sampleDetail(detailCoord);
        float detailBillow = dot(detailNoise, vec3(0.625, 0.25, 0.125));
        float cellularCrinkle = smoothstep(0.24, 0.82, dot(detailNoise, vec3(0.18, 0.32, 0.50)));

        // Wind-stretched fibrous wisps for ragged skirts, sheared edges, and trailing fragments
        vec3 wispCoord = vec3(along * 0.024 - uTime * 0.018, p.y * 0.072 + uTime * 0.010, across * 0.058) + curl * 0.18;
        vec3 wispNoise = sampleDetail(wispCoord);
        float detailWisp = dot(wispNoise, vec3(0.58, 0.28, 0.14));
        detailWisp = mix(detailWisp, cellularCrinkle, 0.18);

        float crestBlend = smoothstep(0.18, 0.62, h)
                         * smoothstep(0.22, 0.76, wType)
                         * (0.72 + 0.28 * convectiveEnergy);
        // Thermally lifted, moist cells develop stronger cauliflower crowns while stable layers remain softer.
        float thermalCrown = pow(max(perlinWorley - mix(0.46, 0.30, convectiveEnergy), 0.0), mix(1.72, 1.08, convectiveEnergy));
        macroBillow = max(macroBillow, thermalCrown * convectiveEnergy * 1.22);
        float mixedDetail = mix(detailWisp, detailBillow, crestBlend);

        float cauliflowerMod = mix(mixedDetail, 1.0 - mixedDetail, smoothstep(0.08, 0.46, h));
        detailCrease = mix(1.0 - mixedDetail, mixedDetail, smoothstep(0.08, 0.46, h));

        // Strong edge erosion turns smooth spheres into torn, feathery wisps while keeping cores solid
        float edgeMask = pow(1.0 - smoothstep(0.06, 0.86, cloudWithCov), 0.78);
        float erodeAmt = mix(0.58, 0.38, smoothstep(0.25, 0.85, cloudWithCov));
        erodeAmt *= 1.0 + convectiveEnergy * 0.08;
        cloudWithCov = remap(cloudWithCov, cauliflowerMod * erodeAmt * edgeMask, 1.0, 0.0, 1.0);
    }

    float stormBoost = mix(1.0, 1.28, uStorm);
    return clamp(cloudWithCov * stormBoost, 0.0, 1.0);
}

// Compute spherical shell ray entry & exit even when inside or above clouds
bool computeCloudShellRange(vec3 ro, vec3 rd, out float startT, out float endT) {
    float innerR = PLANET_RADIUS + uCloudBase;
    float outerR = PLANET_RADIUS + uCloudTop;
    vec2 hitInner = intersectSphere(ro, rd, innerR);
    vec2 hitOuter = intersectSphere(ro, rd, outerR);

    float alt = length(ro - vec3(0.0, -PLANET_RADIUS, 0.0)) - PLANET_RADIUS;
    if (alt < uCloudBase) {
        // Below clouds looking up
        if (hitOuter.y <= 0.0 || hitInner.y <= 0.0) return false;
        startT = max(0.0, hitInner.y);
        endT = min(hitOuter.y, 440.0);
        // Prevent tracing below ground horizon
        if (rd.y < -0.025) return false;
    } else if (alt <= uCloudTop) {
        // Inside cloud layer (fly-through!)
        startT = 0.0;
        if (hitInner.x > 0.0) {
            endT = min(hitInner.x, 420.0);
        } else {
            endT = min(max(hitOuter.y, 0.0), 420.0);
        }
    } else {
        // Above clouds looking down
        if (hitOuter.x <= 0.0) return false;
        startT = hitOuter.x;
        endT = (hitInner.x > 0.0) ? min(hitInner.x, 440.0) : min(hitOuter.y, 440.0);
    }
    return endT > startT;
}

void main() {
    if (uCheckerboard == 1) {
        ivec2 pix = ivec2(gl_FragCoord.xy);
        if (((pix.x + pix.y + uFrameMod) & 1) == 1) {
            fragColor = vec4(0.0);
            return;
        }
    }

    vec2 ndc = vUv * 2.0 - 1.0;
    vec4 midPt = uInvViewProj * vec4(ndc, 0.0, 1.0);
    vec3 rayDir = normalize(midPt.xyz / max(abs(midPt.w), 0.0001) - uCameraPosition);
    vec3 sunDir = normalize(uSunDirection);

    float startT = 0.0;
    float endT = 0.0;
    float transmittance = 1.0;
    vec3 cloudAccum = vec3(0.0);

    if (uCoverage > 0.01 && uDensity > 0.01 && computeCloudShellRange(uCameraPosition, rayDir, startT, endT)) {
        float totalDist = endT - startT;
        float baseStep = totalDist / float(max(uSteps, 8));

        // Animated golden-ratio Blue Noise temporal jitter (parity-stable for checkerboard)
        int jitterStep = (uCheckerboard == 1) ? (uFrameMod / 2) : uFrameMod;
        vec2 blueUV = fract(gl_FragCoord.xy / BLUE_NOISE_SIZE + vec2(float(jitterStep) * 0.61803398875, float(jitterStep) * 0.381966));
        float jitter = texture(uBlueNoise, blueUV).r;

        float sunHeight = clamp(sunDir.y * 0.5 + 0.5, 0.0, 1.0);
        float twilight = exp(-abs(sunDir.y - 0.05) * 6.5);
        vec3 ambientTop = uSkyTop * 0.48 + uCloudTint * 0.52;
        vec3 shadowTint = mix(uSkyTop * 0.42 + uSkyHorizon * 0.24, vec3(0.24, 0.19, 0.34), twilight * 0.55);
        vec3 ambientBottom = mix(shadowTint, vec3(0.19, 0.21, 0.25), 0.35 + uStorm * 0.45);

        float cosTheta = clamp(dot(rayDir, sunDir), -1.0, 1.0);
        // Gentle sub-step blue-noise offset eliminates frame-to-frame strobe flicker
        float t = max(startT, startT + (jitter - 0.15) * baseStep * 0.45);

        for (int i = 0; i < 64; i++) {
            if (i >= uSteps || t > endT) break;
            vec3 samplePos = uCameraPosition + rayDir * t;
            float h = cloudHeightFraction(samplePos);

            // Adaptive step grows gently with distance so horizon cauliflower silhouettes stay sharp
            float adaptiveStep = baseStep * (1.0 + (t - startT) * 0.0018);

            // Conservative empty-space skip. The macro voxel field is generated from
            // the static weather map, while the live shader blends a rotated weather
            // layer and time-varying convective lifecycle. Those live signals can add
            // density where the static SDF says "empty", so only skip when the exact
            // live coverage gate used by cloudDensity guarantees zero density.
            vec4 voxelPeek = sampleVoxelGrid(samplePos, h);
            if (voxelPeek.r < 0.003 && voxelPeek.g > 0.42 && uCoverage < 0.06) {
                float liveCoverageForSkip = sampleEvolvingWeather(samplePos, h, true).r;
                if (liveCoverageForSkip < 0.015) {
                    t += adaptiveStep * (1.18 + voxelPeek.g * 0.90);
                    continue;
                }
            }

            float detailCrease;
            float voxelLightEnergy;
            float localPrecip;
            float d = cloudDensity(samplePos, h, true, detailCrease, voxelLightEnergy, localPrecip);

            if (d > 0.004) {
                float cirrusSoft = (uCloudType == 2)
                    ? 0.36
                    : ((uCloudType == 0 && h > 0.72) ? mix(1.0, 0.42, smoothstep(0.72, 0.90, h)) : 1.0);
                float extinctionCoeff = uDensity * mix(0.13, 0.24, localPrecip) * mix(1.0, 1.35, uStorm) * cirrusSoft;
                float opticalDepth = d * adaptiveStep * extinctionCoeff;
                float sampleAlpha = 1.0 - exp(-opticalDepth);

                // Sun-cone integration: march only to the actual cloud-shell exit.
                // The same extinction coefficient is used by the view ray and light ray,
                // keeping Beer-Lambert attenuation consistent across both integrations.
                float sunTau = 0.0;
                float lightRayStart = 0.0;
                float lightRayEnd = 0.0;
                bool hasSunPath = (sunDir.y > -0.18) &&
                    computeCloudShellRange(samplePos + sunDir * 0.75, sunDir, lightRayStart, lightRayEnd);
                if (uLightSteps > 0 && hasSunPath && lightRayEnd > 0.0) {
                    float lightPathLength = min(lightRayEnd, 360.0);
                    float lightStepLength = lightPathLength / float(max(uLightSteps, 1));
                    // Pixel blue-noise shifts all light samples together, avoiding visible bands
                    // without adding temporal flicker or another texture lookup.
                    float lightJitter = mix(0.30, 0.70, jitter);
                    for (int li = 0; li < 4; li++) {
                        if (li >= uLightSteps) break;
                        float sampleDistance = (float(li) + lightJitter) * lightStepLength;
                        vec3 lPos = samplePos + sunDir * sampleDistance;
                        float lh = cloudHeightFraction(lPos);
                        float lCrease;
                        float lVox;
                        float lPrecip;
                        float lightDensity = cloudDensity(lPos, lh, false, lCrease, lVox, lPrecip);
                        float lightCirrusScale = (uCloudType == 2) ? 0.36 :
                            ((uCloudType == 0 && lh > 0.72) ? mix(1.0, 0.42, smoothstep(0.72, 0.90, lh)) : 1.0);
                        float lightExtinction = uDensity * mix(0.13, 0.24, lPrecip)
                            * mix(1.0, 1.35, uStorm) * lightCirrusScale;
                        sunTau += lightDensity * lightExtinction * lightStepLength;
                        if (sunTau > 8.0) break;
                    }
                }

                // 1) Beer-Lambert transmittance and three-lobe HG phase approximation.
                // More opaque columns receive a bounded multiple-scattering compensation,
                // rather than being artificially brightened by weakening direct shadows.
                float directBeer = exp(-min(sunTau, 12.0));
                float totalLight = 0.0;
                float atten = 1.0;
                float contrib = 1.0;
                float ecc = 1.0;
                for (int oct = 0; oct < 3; oct++) {
                    float beerOct = exp(-min(sunTau * atten, 12.0));
                    float phaseOct = dualHG(cosTheta, ecc);
                    totalLight += contrib * beerOct * phaseOct;
                    atten *= 0.40;
                    contrib *= 0.52;
                    ecc *= 0.55;
                }
                totalLight *= mix(0.70, 1.0, voxelLightEnergy);

                // 2) Height-aware lighting, ambient occlusion and soft internal light bounce.
                float topLight = smoothstep(0.10, 0.82, h);
                float baseShade = mix(0.32, 1.0, topLight);
                float ao = mix(0.54, 1.0, detailCrease);
                // Ordered edges avoid undefined GLSL smoothstep behaviour at night.
                float nightCloudMask = 1.0 - smoothstep(-0.08, 0.14, sunDir.y);
                float multiScatterEnergy = (1.0 - exp(-min(sunTau * 0.62, 6.0)))
                    * mix(0.10, 0.27, voxelLightEnergy) * (0.58 + 0.42 * topLight);
                vec3 bouncedSun = uSunColor * multiScatterEnergy;

                // 3) HG-inspired silver lining, limited by actual light transmittance.
                float edgeThinness = 1.0 - smoothstep(0.14, 0.76, d);
                float silverGlow = pow(max(cosTheta, 0.0001), 7.5) * (0.48 + 0.85 * edgeThinness)
                                 + pow(max(cosTheta, 0.0001), 28.0) * 1.10 * edgeThinness;
                float silverLining = silverGlow * directBeer * max(uCloudSilverLining, 0.0);

                // 4) Powder-like forward scatter on turbulent, optically thin edges.
                float powder = 1.0 - exp(-d * 2.6 * (1.0 + sunTau * 0.45));
                float backCotton = powder * 0.28 * (0.35 + 0.65 * edgeThinness);

                vec3 ambient = mix(ambientBottom, ambientTop, topLight) * ao
                    * (0.55 + 0.45 * voxelLightEnergy);
                vec3 direct = uSunColor * (totalLight * 3.05 * mix(0.72, 1.48, powder)
                    * baseShade + silverLining + backCotton) + bouncedSun;
                vec3 litCloud = uCloudTint * ambient * (0.76 + 0.48 * topLight) + direct;
                litCloud *= mix(0.44, 1.22, sunHeight);
                litCloud *= mix(1.0, clamp(0.12 + 0.26 * uNightAmbience, 0.10, 0.60), nightCloudMask);

                // Rain/storm slate-lead darkening + intra-cloud storm lightning
                vec3 stormLeadColor = vec3(0.20, 0.23, 0.31);
                litCloud = mix(litCloud, stormLeadColor * (0.45 + 0.65 * topLight), clamp(uStorm * 0.52 + localPrecip * 0.34, 0.0, 0.80));
                if (uStormLightning > 0.01) {
                    float coreGlow = smoothstep(0.15, 0.75, d) * (1.0 - topLight * 0.55);
                    litCloud += vec3(0.78, 0.88, 1.0) * uStormLightning * (0.65 + 1.45 * coreGlow);
                }

                cloudAccum += transmittance * sampleAlpha * litCloud;
                transmittance *= (1.0 - sampleAlpha);
                if (transmittance < 0.015) break;

                t += adaptiveStep;
            } else {
                t += adaptiveStep * 1.25;
            }
        }

        // Distance aerial fade along horizon
        float aerial = exp(-startT * 0.0012 * (0.7 + 0.3 * uMieScale));
        vec3 horizonFog = mix(uSkyHorizon, uCloudTint, 0.42);
        cloudAccum = mix(horizonFog * (1.0 - transmittance), cloudAccum, aerial);
    }

    // Volumetric Crepuscular God Rays (sun shafts attenuated by Weather Map along view cone)
    if (uGodRaysEnabled == 1 && uCoverage > 0.05) {
        float sunDot = dot(rayDir, sunDir);
        float dayMask = smoothstep(-0.06, 0.12, sunDir.y);
        if (sunDot > 0.25 && dayMask > 0.02) {
            float shaftMask = 0.0;
            float shaftSamples = 6.0;
            for (int g = 0; g < 6; g++) {
                float rayFrac = (float(g) + 0.5) / shaftSamples;
                vec3 rayPt = uCameraPosition + mix(rayDir, sunDir, rayFrac * 0.35) * (uCloudBase + 28.0);
                float wCov = texture(uWeatherMap, weatherUvFromWorld(rayPt, 0.5)).r;
                shaftMask += (1.0 - smoothstep(0.28, 0.72, wCov));
            }
            shaftMask /= shaftSamples;
            float forwardPhase = pow(max(sunDot, 0.0001), 7.0);
            float shaftVisibility = smoothstep(0.12, 0.82, shaftMask);
            float rays = forwardPhase * shaftVisibility * (0.24 + 0.52 * transmittance)
                * (1.0 - uStorm * 0.65);
            cloudAccum += uSunColor * rays * (0.40 + 0.60 * clamp(uMieScale, 0.0, 2.0))
                * max(uSunCorona, 0.0) * dayMask;
        }
    }

    // Pack linear HDR cloud radiance (range 0..3.5) and opacity (1 - transmittance) into RGBA8
    vec3 packedRadiance = clamp(cloudAccum / 3.5, 0.0, 1.0);
    float opacity = clamp(1.0 - transmittance, 0.0, 1.0);
    fragColor = vec4(packedRadiance, opacity);
}
"""

    const val CLOUD_TEMPORAL_FRAGMENT = """#version 300 es
precision highp float;

uniform sampler2D uCurrCloudTex;
uniform sampler2D uPrevCloudTex;
uniform mat4 uInvViewProj;
uniform mat4 uPrevViewProj;
uniform vec3 uCameraPosition;
uniform vec2 uTexelSize;
uniform float uCloudBase;
uniform float uCloudTop;
uniform float uHistoryValid;
uniform int uTemporalEnabled;
uniform int uCheckerboard;
uniform int uFrameMod;

in vec2 vUv;
out vec4 fragColor;

vec4 fetchCurr(ivec2 coord, ivec2 maxCoord) {
    return texelFetch(uCurrCloudTex, clamp(coord, ivec2(0), maxCoord), 0);
}

void main() {
    ivec2 pix = ivec2(gl_FragCoord.xy);
    ivec2 texSize = textureSize(uCurrCloudTex, 0);
    ivec2 maxCoord = max(texSize - ivec2(1), ivec2(0));

    bool isSkipped = (uCheckerboard == 1) && (((pix.x + pix.y + uFrameMod) & 1) == 1);
    vec4 curr;
    vec4 minC;
    vec4 maxC;

    if (isSkipped) {
        // All 4 cardinal neighbors were raymarched this frame
        vec4 nL = fetchCurr(pix + ivec2(-1, 0), maxCoord);
        vec4 nR = fetchCurr(pix + ivec2( 1, 0), maxCoord);
        vec4 nD = fetchCurr(pix + ivec2( 0,-1), maxCoord);
        vec4 nU = fetchCurr(pix + ivec2( 0, 1), maxCoord);
        curr = (nL + nR + nD + nU) * 0.25;
        minC = min(min(nL, nR), min(nD, nU));
        maxC = max(max(nL, nR), max(nD, nU));
    } else {
        curr = fetchCurr(pix, maxCoord);
        minC = curr;
        maxC = curr;
        if (uCheckerboard == 1) {
            // Diagonal neighbors share the same parity and were also raymarched this frame
            vec4 d0 = fetchCurr(pix + ivec2(-1, -1), maxCoord);
            vec4 d1 = fetchCurr(pix + ivec2( 1, -1), maxCoord);
            vec4 d2 = fetchCurr(pix + ivec2(-1,  1), maxCoord);
            vec4 d3 = fetchCurr(pix + ivec2( 1,  1), maxCoord);
            minC = min(minC, min(min(d0, d1), min(d2, d3)));
            maxC = max(maxC, max(max(d0, d1), max(d2, d3)));
        } else {
            for (int y = -1; y <= 1; y++) {
                for (int x = -1; x <= 1; x++) {
                    vec4 nb = fetchCurr(pix + ivec2(x, y), maxCoord);
                    minC = min(minC, nb);
                    maxC = max(maxC, nb);
                }
            }
        }
    }

    if (uTemporalEnabled == 0 || uHistoryValid < 0.5) {
        fragColor = curr;
        return;
    }

    // Reproject exact mid-shell cloud ray intersection into previous frame UV
    vec2 ndc = vUv * 2.0 - 1.0;
    vec4 midPt = uInvViewProj * vec4(ndc, 0.0, 1.0);
    vec3 rayDir = normalize(midPt.xyz / max(abs(midPt.w), 0.0001) - uCameraPosition);
    vec3 planetCenter = vec3(0.0, -850.0, 0.0);
    float midR = 850.0 + mix(uCloudBase, uCloudTop, 0.42);
    vec3 oc = uCameraPosition - planetCenter;
    float b = dot(oc, rayDir);
    float disc = b * b - (dot(oc, oc) - midR * midR);
    float hitT = (disc >= 0.0) ? (-b + sqrt(disc)) : 120.0;
    float projDist = clamp(hitT > 0.0 ? hitT : 120.0, 24.0, 320.0);
    vec3 worldCloudPt = uCameraPosition + rayDir * projDist;

    vec4 prevClip = uPrevViewProj * vec4(worldCloudPt, 1.0);
    if (prevClip.w <= 0.0001) {
        fragColor = curr;
        return;
    }
    vec2 prevUv = (prevClip.xy / prevClip.w) * 0.5 + 0.5;
    if (prevUv.x < 0.002 || prevUv.x > 0.998 || prevUv.y < 0.002 || prevUv.y > 0.998) {
        fragColor = curr;
        return;
    }

    vec4 hist = clamp(texture(uPrevCloudTex, prevUv), minC, maxC);
    float motion = length(prevUv - vUv);
    float baseBlend = isSkipped ? 0.76 : 0.60;
    float blend = clamp(baseBlend - motion * 5.8, isSkipped ? 0.26 : 0.12, 0.78);
    fragColor = mix(curr, hist, blend);
}
"""

    const val CLOUD_COMPOSITE_FRAGMENT = """#version 300 es
precision highp float;

uniform sampler2D uCloudHistoryTex;
uniform int uHasCloudTex;
uniform mat4 uInvViewProj;
uniform vec3 uCameraPosition;
uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uSkyTop;
uniform vec3 uSkyHorizon;
uniform float uRayleighScale;
uniform float uMieScale;
uniform float uStorm;
uniform float uStormLightning;
uniform float uNightAmbience;
uniform float uSunCorona;
uniform float uExposure;
uniform int uOutputLinearHdr;

in vec2 vUv;
out vec4 fragColor;
""" + HILLAIRE_ATMOSPHERE_GLSL + """
vec3 acesFilmic(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec2 ndc = vUv * 2.0 - 1.0;
    vec4 midPt = uInvViewProj * vec4(ndc, 0.0, 1.0);
    vec3 rayDir = normalize(midPt.xyz / max(abs(midPt.w), 0.0001) - uCameraPosition);
    vec3 sunDir = normalize(uSunDirection);

    vec3 sky = evalHillaireSky(
        rayDir, sunDir, uSunColor, uSkyTop, uSkyHorizon,
        uRayleighScale, uMieScale, uStorm, uStormLightning,
        uNightAmbience, uSunCorona
    );

    vec4 cloudPacked = (uHasCloudTex == 1) ? texture(uCloudHistoryTex, vUv) : vec4(0.0);
    vec3 cloudLinear = cloudPacked.rgb * 3.5;
    float transmittance = clamp(1.0 - cloudPacked.a, 0.0, 1.0);
    vec3 hdr = sky * transmittance + cloudLinear;

    if (uOutputLinearHdr == 1) {
        fragColor = vec4(max(hdr, vec3(0.0)), 1.0);
        return;
    }

    vec3 mapped = acesFilmic(hdr * uExposure);
    vec3 srgb = pow(mapped, vec3(1.0 / 2.2));
    fragColor = vec4(srgb, 1.0);
}
"""

    const val SHADOW_VERTEX = """#version 300 es
layout(location = 0) in vec3 aPosition;
uniform mat4 uLightMVP;
void main() {
    gl_Position = uLightMVP * vec4(aPosition, 1.0);
}
"""

    const val SHADOW_FRAGMENT = """#version 300 es
precision mediump float;
void main() {
}
"""

    const val DEPTH_NORMAL_VERTEX = """#version 300 es
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
uniform mat4 uModel;
uniform mat4 uViewProj;
out vec3 vWorldNormal;
void main() {
    vec4 worldPos = uModel * vec4(aPosition, 1.0);
    vWorldNormal = normalize(mat3(transpose(inverse(uModel))) * aNormal);
    gl_Position = uViewProj * worldPos;
}
"""

    const val DEPTH_NORMAL_FRAGMENT = """#version 300 es
precision mediump float;
uniform float uGlossiness;
in vec3 vWorldNormal;
out vec4 fragColor;
void main() {
    vec3 n = normalize(vWorldNormal);
    fragColor = vec4(n * 0.5 + 0.5, clamp(uGlossiness, 0.02, 1.0));
}
"""

    const val GTAO_FRAGMENT = """#version 300 es
precision highp float;

uniform sampler2D uSceneDepthTex;
uniform sampler2D uSceneNormalTex;
uniform mat4 uInvViewProj;
uniform mat4 uViewProj;
uniform vec3 uCameraPos;
uniform vec2 uTexelSize;

in vec2 vUv;
out vec4 fragColor;

vec3 worldPosFromDepth(vec2 uv, float depth) {
    vec4 ndc = vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 wp = uInvViewProj * ndc;
    return wp.xyz / max(abs(wp.w), 0.0001);
}

float ign(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

void main() {
    float centerDepth = texture(uSceneDepthTex, vUv).r;
    if (centerDepth >= 0.9995) {
        fragColor = vec4(1.0);
        return;
    }
    vec4 normSample = texture(uSceneNormalTex, vUv);
    if (normSample.a < 0.01) {
        fragColor = vec4(1.0);
        return;
    }

    vec3 P = worldPosFromDepth(vUv, centerDepth);
    vec3 N = normalize(normSample.xyz * 2.0 - 1.0);
    float camDist = length(P - uCameraPos);
    float radiusWorld = clamp(0.45 + camDist * 0.05, 0.45, 2.2);

    float angleJitter = ign(gl_FragCoord.xy) * 6.2831853;
    float occ = 0.0;
    float weightSum = 0.0;

    // 4 interleaved directions x 3 horizon steps (12 taps at half-res)
    for (int d = 0; d < 4; d++) {
        float ang = angleJitter + float(d) * 1.5707963;
        vec2 dir = vec2(cos(ang), sin(ang));
        float maxSin = 0.0;
        for (int s = 1; s <= 3; s++) {
            float frac = float(s) / 3.0;
            vec2 stepUv = vUv + dir * uTexelSize * (3.5 + frac * 14.0);
            if (stepUv.x < 0.002 || stepUv.x > 0.998 || stepUv.y < 0.002 || stepUv.y > 0.998) continue;
            float sd = texture(uSceneDepthTex, stepUv).r;
            if (sd >= 0.9995) continue;
            vec3 sp = worldPosFromDepth(stepUv, sd);
            vec3 delta = sp - P;
            float dist = length(delta);
            if (dist < 0.015 || dist > radiusWorld * 1.6) continue;
            float cosHorizon = dot(delta / dist, N);
            float falloff = 1.0 - smoothstep(radiusWorld * 0.45, radiusWorld * 1.6, dist);
            maxSin = max(maxSin, clamp(cosHorizon - 0.08, 0.0, 1.0) * falloff);
        }
        occ += maxSin;
        weightSum += 1.0;
    }

    float ao = 1.0 - clamp((occ / max(weightSum, 1.0)) * 1.15, 0.0, 0.78);
    fragColor = vec4(ao, ao, ao, 1.0);
}
"""

    const val PBR_VERTEX = """#version 300 es
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aTexCoord;

uniform mat4 uModel;
uniform mat4 uViewProj;

out vec3 vWorldPos;
out vec3 vWorldNormal;
out vec2 vTexCoord;

void main() {
    vec4 worldPos = uModel * vec4(aPosition, 1.0);
    vWorldPos = worldPos.xyz;
    vWorldNormal = normalize(mat3(transpose(inverse(uModel))) * aNormal);
    vTexCoord = aTexCoord;
    gl_Position = uViewProj * worldPos;
}
"""

    const val PBR_FRAGMENT = """#version 300 es
precision highp float;

#define MAX_LOCAL_LIGHTS 4
#define MAX_WATER_CAUSTIC_VOLUMES 4

uniform vec3 uCameraPos;
uniform vec2 uViewportSize;
uniform mat4 uViewProj;
uniform int uQualityTier;
uniform float uTime;
uniform float uShadowSoftness;
uniform vec3 uBaseColor;
uniform float uRoughness;
uniform float uMetalness;
uniform float uMicroDetail;
uniform float uWetness;
uniform float uTransmission;
uniform float uIor;
uniform float uDispersion;
uniform vec3 uEmissive;
uniform float uEmissiveIntensity;

uniform int uHasBaseMap;
uniform int uHasNormalMap;
uniform int uHasRoughnessMap;
uniform int uHasMetalnessMap;
uniform int uHasAoMap;
uniform sampler2D uBaseMap;
uniform sampler2D uNormalMap;
uniform sampler2D uRoughnessMap;
uniform sampler2D uMetalnessMap;
uniform sampler2D uAoMap;

// Screen-space Refraction for transmissive glass / liquids
uniform int uHasRefraction;
uniform sampler2D uRefractionTex;
uniform sampler2D uRefractionDepthTex;
uniform float uNearPlane;
uniform float uFarPlane;

// Submerged Voronoi Caustics projected onto opaque underwater surfaces
uniform int uWaterVolumeCount;
uniform vec4 uWaterBoundsMin[MAX_WATER_CAUSTIC_VOLUMES]; // minX, bottomY, minZ, causticIntensity
uniform vec4 uWaterBoundsMax[MAX_WATER_CAUSTIC_VOLUMES]; // maxX, topY, maxZ, causticScale

uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform float uSunIntensity;
uniform vec3 uHemiSky;
uniform vec3 uHemiGround;
uniform float uHemiIntensity;
uniform float uAmbientIntensity;
uniform float uEnvIntensity;
uniform float uExposure;
uniform int uOutputLinearHdr;

// L1 Spherical Harmonics GI Probe (baked across time-of-day + dynamic sky/ground bounce)
uniform vec3 uSh0;
uniform vec3 uSh1X;
uniform vec3 uSh1Y;
uniform vec3 uSh1Z;

// Box-projected Prefiltered Environment Cubemap
uniform samplerCube uEnvCubemap;
uniform int uHasEnvCubemap;
uniform vec3 uProbeCenter;
uniform vec3 uProbeBoxMin;
uniform vec3 uProbeBoxMax;

// Cascaded Shadow Maps (2-3 cascades) with raw depth sampler2D for PCSS contact-hardening soft shadows
uniform int uShadowsEnabled;
uniform int uCascadeCount;
uniform mat4 uLightSpaceMatrix0;
uniform mat4 uLightSpaceMatrix1;
uniform mat4 uLightSpaceMatrix2;
uniform vec3 uCascadeTexelWorld;
uniform float uShadowMapSize;
uniform sampler2D uShadowMap0;
uniform sampler2D uShadowMap1;
uniform sampler2D uShadowMap2;

// Spot Light Shadows (up to 2 on High+)
uniform int uSpotShadowCount;
uniform int uSpotShadowLightIdx0;
uniform int uSpotShadowLightIdx1;
uniform mat4 uSpotShadowMatrix0;
uniform mat4 uSpotShadowMatrix1;
uniform float uSpotShadowMapSize;
uniform sampler2D uSpotShadowMap0;
uniform sampler2D uSpotShadowMap1;

// Screen-space Contact Shadows & Half-res GTAO
uniform int uContactShadowsEnabled;
uniform int uGtaoEnabled;
uniform sampler2D uSceneDepthTex;
uniform sampler2D uGtaoTex;

uniform float uCloudTime;
uniform float uCloudCoverage;
uniform float uCloudDensity;
uniform float uCloudBase;
uniform vec2 uCloudWind;
uniform int uCloudShadowsEnabled;
uniform sampler2D uWeatherMap;

uniform vec3 uSkyTop;
uniform vec3 uSkyHorizon;
uniform float uRayleighScale;
uniform float uMieScale;
uniform float uStormLightning;

uniform vec3 uFogColor;
uniform float uFogNear;
uniform float uFogFar;

uniform int uLocalLightCount;
uniform vec3 uLocalLightPos[MAX_LOCAL_LIGHTS];
uniform vec3 uLocalLightColor[MAX_LOCAL_LIGHTS];
uniform float uLocalLightIntensity[MAX_LOCAL_LIGHTS];
uniform float uLocalLightDistance[MAX_LOCAL_LIGHTS];
uniform int uLocalLightType[MAX_LOCAL_LIGHTS]; // 0 = point, 1 = spot
uniform vec3 uLocalLightDir[MAX_LOCAL_LIGHTS];
uniform float uLocalLightCosAngle[MAX_LOCAL_LIGHTS];

in vec3 vWorldPos;
in vec3 vWorldNormal;
in vec2 vTexCoord;

out vec4 fragColor;

float interleavedGradientNoise(vec2 screenPos) {
    return fract(52.9829189 * fract(dot(screenPos, vec2(0.06711056, 0.00583715))));
}

float pbrHash21(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

vec2 pbrHash22(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

float pbrValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(pbrHash21(i), pbrHash21(i + vec2(1.0, 0.0)), u.x),
        mix(pbrHash21(i + vec2(0.0, 1.0)), pbrHash21(i + vec2(1.0, 1.0)), u.x),
        u.y
    );
}

float pbrFbm(vec2 p) {
    float v = 0.0;
    float a = 0.52;
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 3; i++) {
        v += a * pbrValueNoise(p);
        p = rot * p * 2.13 + vec2(11.3, 5.7);
        a *= 0.48;
    }
    return v;
}

float evalVoronoiCausticOctave(vec2 p, float timeShift) {
    vec2 n = floor(p);
    vec2 f = fract(p);
    float d1 = 8.0;
    for (int j = -1; j <= 1; j++) {
        for (int i = -1; i <= 1; i++) {
            vec2 g = vec2(float(i), float(j));
            vec2 o = pbrHash22(n + g);
            o = 0.5 + 0.44 * sin(timeShift + 6.2831853 * o);
            vec2 r = g + o - f;
            float d = dot(r, r);
            if (d < d1) d1 = d;
        }
    }
    float dist = sqrt(d1);
    return pow(clamp(dist * 1.38, 0.0, 1.0), 3.4);
}

float evalDualVoronoiCaustics(vec2 xz, float scale, float t) {
    vec2 p1 = xz * (1.85 * max(scale, 0.25)) + vec2(t * 0.24, -t * 0.18);
    float c1 = evalVoronoiCausticOctave(p1, t * 1.75);
    if (uQualityTier <= 0) return c1;
    vec2 p2 = vec2(xz.x * 0.82 - xz.y * 0.57, xz.x * 0.57 + xz.y * 0.82) * (3.25 * max(scale, 0.25)) - vec2(t * 0.31, t * 0.21);
    float c2 = evalVoronoiCausticOctave(p2, -t * 1.45);
    return clamp(c1 * 0.68 + c2 * 0.52, 0.0, 1.65);
}

vec2 vogelDiskSample(int sampleIdx, int totalSamples, float phi) {
    float goldenAngle = 2.39996323;
    float r = sqrt((float(sampleIdx) + 0.5) / float(totalSamples));
    float theta = float(sampleIdx) * goldenAngle + phi;
    return vec2(r * cos(theta), r * sin(theta));
}

float fetchShadowDepth(int cascadeIdx, vec2 uv) {
    if (cascadeIdx == 0) return texture(uShadowMap0, uv).r;
    if (cascadeIdx == 1) return texture(uShadowMap1, uv).r;
    return texture(uShadowMap2, uv).r;
}

float sampleShadowPcss(int cascadeIdx, vec3 proj, float searchRadiusTexels, float maxFilterTexels, float phi) {
    float texel = 1.0 / max(uShadowMapSize, 256.0);
    int blockerSamples = (uQualityTier <= 0) ? 0 : ((uQualityTier == 1) ? 6 : ((uQualityTier == 2) ? 10 : 14));
    int pcfSamples = (uQualityTier <= 0) ? 4 : ((uQualityTier == 1) ? 8 : ((uQualityTier == 2) ? 12 : 16));
    float softness = clamp(uShadowSoftness, 0.0, 2.5);
    if (softness < 0.04) blockerSamples = 0;

    float filterRadius = mix(0.65, maxFilterTexels * max(softness, 0.2), 0.35);
    if (blockerSamples > 0) {
        float blockerSum = 0.0;
        int blockerCount = 0;
        float sRad = searchRadiusTexels * (0.45 + 0.55 * softness);
        for (int i = 0; i < 14; i++) {
            if (i >= blockerSamples) break;
            vec2 off = vogelDiskSample(i, blockerSamples, phi) * sRad * texel;
            vec2 suv = clamp(proj.xy + off, vec2(0.001), vec2(0.999));
            float mapD = fetchShadowDepth(cascadeIdx, suv);
            if (mapD < proj.z) {
                blockerSum += mapD;
                blockerCount++;
            }
        }
        if (blockerCount == 0) return 1.0;
        float avgBlocker = blockerSum / float(blockerCount);
        float receiverDist = max(proj.z - avgBlocker, 0.0);
        // Contact-hardening penumbra: ultra-crisp near contact (receiverDist ~ 0), lush soft penumbra far away
        float penumbra = clamp(pow(receiverDist * 56.0, 0.72), 0.0, 1.0);
        filterRadius = mix(0.55, maxFilterTexels * softness, penumbra);
    }

    float lit = 0.0;
    for (int i = 0; i < 16; i++) {
        if (i >= pcfSamples) break;
        vec2 off = vogelDiskSample(i, pcfSamples, phi + 1.0471975) * filterRadius * texel;
        vec2 suv = clamp(proj.xy + off, vec2(0.001), vec2(0.999));
        float mapD = fetchShadowDepth(cascadeIdx, suv);
        lit += step(proj.z, mapD);
    }
    return lit / float(pcfSamples);
}

vec3 projectCascade(mat4 lightMat, vec3 worldPos, vec3 geomN, float texelWorld, float NdotL) {
    float normalScale = texelWorld * mix(1.85, 0.45, NdotL);
    vec4 ls = lightMat * vec4(worldPos + geomN * normalScale, 1.0);
    vec3 ndc = ls.xyz / max(ls.w, 0.0001);
    return ndc * 0.5 + 0.5;
}

bool inCascadeBounds(vec3 proj) {
    return proj.x > 0.015 && proj.x < 0.985 && proj.y > 0.015 && proj.y < 0.985 && proj.z > 0.005 && proj.z < 0.995;
}

float computeCsmShadowFactor(vec3 worldPos, vec3 geomN, vec3 sunDir) {
    if (uShadowsEnabled == 0) return 1.0;
    float NdotL = clamp(dot(geomN, sunDir), 0.0, 1.0);
    float phi = interleavedGradientNoise(gl_FragCoord.xy) * 6.2831853;
    float depthBias = max(0.00055 * (1.0 - NdotL), 0.00014);

    vec3 p0 = projectCascade(uLightSpaceMatrix0, worldPos, geomN, uCascadeTexelWorld.x, NdotL);
    p0.z -= depthBias;
    if (inCascadeBounds(p0)) {
        float s0 = sampleShadowPcss(0, p0, 9.5, 7.2, phi);
        float edgeDist = max(abs(p0.x - 0.5), abs(p0.y - 0.5)) * 2.0;
        if (edgeDist > 0.80 && uCascadeCount > 1) {
            vec3 p1 = projectCascade(uLightSpaceMatrix1, worldPos, geomN, uCascadeTexelWorld.y, NdotL);
            p1.z -= depthBias * 1.4;
            if (inCascadeBounds(p1)) {
                float s1 = sampleShadowPcss(1, p1, 5.5, 4.2, phi);
                return mix(s0, s1, smoothstep(0.80, 0.97, edgeDist));
            }
        }
        return s0;
    }

    if (uCascadeCount > 1) {
        vec3 p1 = projectCascade(uLightSpaceMatrix1, worldPos, geomN, uCascadeTexelWorld.y, NdotL);
        p1.z -= depthBias * 1.4;
        if (inCascadeBounds(p1)) {
            float s1 = sampleShadowPcss(1, p1, 5.5, 4.2, phi);
            float edgeDist = max(abs(p1.x - 0.5), abs(p1.y - 0.5)) * 2.0;
            if (edgeDist > 0.82 && uCascadeCount > 2) {
                vec3 p2 = projectCascade(uLightSpaceMatrix2, worldPos, geomN, uCascadeTexelWorld.z, NdotL);
                p2.z -= depthBias * 2.0;
                if (inCascadeBounds(p2)) {
                    float s2 = sampleShadowPcss(2, p2, 3.0, 2.5, phi);
                    return mix(s1, s2, smoothstep(0.82, 0.97, edgeDist));
                }
            }
            return s1;
        }
    }

    if (uCascadeCount > 2) {
        vec3 p2 = projectCascade(uLightSpaceMatrix2, worldPos, geomN, uCascadeTexelWorld.z, NdotL);
        p2.z -= depthBias * 2.0;
        if (inCascadeBounds(p2)) {
            return sampleShadowPcss(2, p2, 3.0, 2.5, phi);
        }
    }
    return 1.0;
}

float computeSpotShadow(int slot, vec3 worldPos, vec3 geomN, vec3 lightDir) {
    mat4 mat = (slot == 0) ? uSpotShadowMatrix0 : uSpotShadowMatrix1;
    float NdotL = clamp(dot(geomN, lightDir), 0.0, 1.0);
    vec4 ls = mat * vec4(worldPos + geomN * mix(0.035, 0.008, NdotL), 1.0);
    if (ls.w <= 0.001) return 1.0;
    vec3 proj = (ls.xyz / ls.w) * 0.5 + 0.5;
    if (!inCascadeBounds(proj)) return 1.0;
    float refZ = clamp(proj.z - max(0.00085 * (1.0 - NdotL), 0.00022), 0.0, 1.0);
    float texel = 1.0 / max(uSpotShadowMapSize, 256.0);
    float phi = interleavedGradientNoise(gl_FragCoord.xy + float(slot) * 19.0) * 6.2831853;
    int taps = (uQualityTier >= 2) ? 8 : 4;
    float filt = mix(0.9, 2.6, clamp(uShadowSoftness * 0.65, 0.0, 1.4));
    float sum = 0.0;
    for (int i = 0; i < 8; i++) {
        if (i >= taps) break;
        vec2 off = vogelDiskSample(i, taps, phi) * filt * texel;
        vec2 uv = clamp(proj.xy + off, vec2(0.001), vec2(0.999));
        float mapD = (slot == 0) ? texture(uSpotShadowMap0, uv).r : texture(uSpotShadowMap1, uv).r;
        sum += step(refZ, mapD);
    }
    return sum / float(taps);
}

// Fast Screen-Space Contact Shadows along sunDir
float computeContactShadow(vec3 worldPos, vec3 geomN, vec3 sunDir) {
    if (uContactShadowsEnabled == 0) return 1.0;
    float camDist = length(uCameraPos - worldPos);
    if (camDist > 42.0) return 1.0;
    float marchRange = clamp(0.16 + camDist * 0.025, 0.20, 0.68);
    float jitter = interleavedGradientNoise(gl_FragCoord.xy);
    float occ = 0.0;
    vec3 startPos = worldPos + geomN * 0.025;
    for (int i = 0; i < 6; i++) {
        float frac = (float(i) + 0.35 + 0.45 * jitter) / 6.0;
        vec3 sampleWorld = startPos + sunDir * (frac * marchRange);
        vec4 clip = uViewProj * vec4(sampleWorld, 1.0);
        if (clip.w <= 0.001) continue;
        vec3 ndc = clip.xyz / clip.w;
        vec2 uv = ndc.xy * 0.5 + 0.5;
        if (uv.x < 0.002 || uv.x > 0.998 || uv.y < 0.002 || uv.y > 0.998) continue;
        float sampleDepth = ndc.z * 0.5 + 0.5;
        float sceneDepth = texture(uSceneDepthTex, uv).r;
        float diff = sampleDepth - sceneDepth;
        float minBias = 0.00018;
        float maxThick = 0.0035;
        if (diff > minBias && diff < maxThick) {
            occ = max(occ, 1.0 - smoothstep(0.65, 1.0, frac));
        }
    }
    float distFade = 1.0 - smoothstep(26.0, 42.0, camDist);
    return 1.0 - clamp(occ * 0.85 * distFade, 0.0, 0.85);
}

// Project sun ray up to cloud shell base and sample evolved Nubis 2D Weather Map for terrain cloud shadows
float computeCloudShadowFactor(vec3 worldPos, vec3 sunDir) {
    if (uCloudShadowsEnabled == 0 || uCloudCoverage < 0.02 || uCloudDensity < 0.02) return 1.0;
    float dy = max(sunDir.y, 0.14);
    float tHit = max(0.0, (uCloudBase - worldPos.y) / dy);
    vec2 cloudHitXZ = worldPos.xz + sunDir.xz * min(tHit, 260.0);
    vec2 baseA = cloudHitXZ * 0.0028 + uCloudWind * uCloudTime * 0.0022 + vec2(0.5);
    float bend = sin(baseA.y * 6.28318 + uCloudTime * 0.025) * 0.035;
    vec2 uvA = fract(baseA + vec2(bend, -bend * 0.6));
    vec2 rotXZ = vec2(cloudHitXZ.x * 0.80 - cloudHitXZ.y * 0.60, cloudHitXZ.x * 0.60 + cloudHitXZ.y * 0.80);
    vec2 uvB = fract(rotXZ * 0.0021 + uCloudWind * uCloudTime * 0.0015 + vec2(uCloudTime * 0.0016, -uCloudTime * 0.0012) + vec2(0.31, 0.67));
    vec4 weather = mix(texture(uWeatherMap, uvA), texture(uWeatherMap, uvB), 0.35);
    float cov = weather.r * uCloudCoverage;
    float precip = weather.b;
    float shadowStrength = clamp(cov * uCloudDensity * (0.42 + 0.35 * precip), 0.0, 0.72);
    return 1.0 - shadowStrength;
}

vec3 evalShIrradiance(vec3 N) {
    vec3 irr = uSh0 + uSh1Y * N.y + uSh1Z * N.z + uSh1X * N.x;
    return max(irr, vec3(0.0));
}

vec3 boxProjectDir(vec3 R, vec3 worldPos) {
    vec3 safeR = vec3(
        abs(R.x) < 0.0001 ? 0.0001 : R.x,
        abs(R.y) < 0.0001 ? 0.0001 : R.y,
        abs(R.z) < 0.0001 ? 0.0001 : R.z
    );
    vec3 firstPlane = (uProbeBoxMax - worldPos) / safeR;
    vec3 secondPlane = (uProbeBoxMin - worldPos) / safeR;
    vec3 furthest = max(firstPlane, secondPlane);
    float dist = min(min(furthest.x, furthest.y), furthest.z);
    vec3 hitPos = worldPos + R * dist;
    return normalize(hitPos - uProbeCenter);
}

float evalGgxSpec(vec3 N, vec3 V, vec3 L, float roughness) {
    vec3 H = normalize(V + L);
    float NdotL = max(dot(N, L), 0.0);
    if (NdotL <= 0.0) return 0.0;
    float NdotV = max(dot(N, V), 0.001);
    float NdotH = max(dot(N, H), 0.0);
    float a = max(roughness * roughness, 0.015);
    float a2 = a * a;
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D = a2 / max(3.14159265 * denom * denom, 0.0001);
    float k = (roughness + 1.0);
    k = (k * k) / 8.0;
    float G1 = NdotV / (NdotV * (1.0 - k) + k);
    float G2 = NdotL / (NdotL * (1.0 - k) + k);
    return (D * G1 * G2) / max(4.0 * NdotV * NdotL, 0.001);
}

vec3 computePbrLight(
    vec3 N,
    vec3 V,
    vec3 albedo,
    float roughness,
    float metalness,
    float clearCoatWeight,
    float clearCoatRough,
    vec3 lightDir,
    vec3 lightRadiance,
    out vec3 outSpecOnly
) {
    vec3 H = normalize(V + lightDir);
    float NdotL = max(dot(N, lightDir), 0.0);
    if (NdotL <= 0.0) {
        outSpecOnly = vec3(0.0);
        return vec3(0.0);
    }
    float NdotV = max(dot(N, V), 0.001);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);

    vec3 F0 = mix(vec3(0.04), albedo, metalness);
    vec3 F = F0 + (1.0 - F0) * pow(max(1.0 - VdotH, 0.0001), 5.0);

    float a = max(roughness * roughness, 0.035);
    float a2 = a * a;
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D = a2 / max(3.14159265 * denom * denom, 0.0001);

    float k = (roughness + 1.0);
    k = (k * k) / 8.0;
    float G1 = NdotV / (NdotV * (1.0 - k) + k);
    float G2 = NdotL / (NdotL * (1.0 - k) + k);
    float G = G1 * G2;

    vec3 specular = (D * G * F) / max(4.0 * NdotV * NdotL, 0.001);
    vec3 coatSpec = vec3(0.0);
    if (clearCoatWeight > 0.01) {
        float Fcoat = 0.02 + 0.98 * pow(max(1.0 - VdotH, 0.0001), 5.0);
        coatSpec = vec3(evalGgxSpec(N, V, lightDir, clearCoatRough) * Fcoat * clearCoatWeight);
    }

    vec3 kD = (vec3(1.0) - F) * (1.0 - metalness);
    vec3 diffuse = kD * albedo / 3.14159265;
    outSpecOnly = (specular + coatSpec) * lightRadiance * NdotL;
    return (diffuse + specular + coatSpec) * lightRadiance * NdotL;
}

vec3 acesFilmic(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec3 albedo = pow(uBaseColor, vec3(2.2));
    if (uHasBaseMap == 1) {
        vec4 tex = texture(uBaseMap, vTexCoord);
        albedo *= pow(tex.rgb, vec3(2.2));
    }

    float roughness = uRoughness;
    if (uHasRoughnessMap == 1) {
        roughness *= texture(uRoughnessMap, vTexCoord).g;
    }
    roughness = clamp(roughness, 0.04, 1.0);

    float metalness = uMetalness;
    if (uHasMetalnessMap == 1) {
        metalness *= texture(uMetalnessMap, vTexCoord).b;
    }
    metalness = clamp(metalness, 0.0, 1.0);

    float ao = 1.0;
    if (uHasAoMap == 1) {
        ao = texture(uAoMap, vTexCoord).r;
    }
    vec2 screenUv = clamp(gl_FragCoord.xy / max(uViewportSize, vec2(1.0)), vec2(0.001), vec2(0.999));
    if (uGtaoEnabled == 1) {
        float gtao = texture(uGtaoTex, screenUv).r;
        ao *= mix(1.0, gtao, 0.80);
    }

    vec3 geomN = normalize(vWorldNormal);
    vec3 N = geomN;
    if (uHasNormalMap == 1) {
        vec3 nm = texture(uNormalMap, vTexCoord).xyz * 2.0 - 1.0;
        vec3 up = abs(N.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
        vec3 T = normalize(cross(up, N));
        vec3 B = cross(N, T);
        N = normalize(T * nm.x + B * nm.y + N * nm.z);
    }

    // Procedural world-space micro-detail (mineral/stucco/stone grain normal & roughness micro-variation)
    float micro = clamp(uMicroDetail, 0.0, 1.0);
    if (micro > 0.01) {
        vec2 mp = vWorldPos.xz * 7.5 + vec2(vWorldPos.y * 5.2);
        float mC = pbrFbm(mp);
        float mX = pbrFbm(mp + vec2(0.04, 0.0));
        float mZ = pbrFbm(mp + vec2(0.0, 0.04));
        vec3 microPerturb = vec3((mC - mX) * 6.5, 0.0, (mC - mZ) * 6.5) * micro * 0.48;
        N = normalize(N + microPerturb);
        roughness = clamp(roughness + (mC - 0.5) * 0.22 * micro, 0.04, 1.0);
        albedo *= 1.0 + (mC - 0.5) * 0.14 * micro;
    }

    // Wetness & organic surface puddles (porous darkening + puddle smoothing + clear-coat water film)
    float wet = clamp(uWetness, 0.0, 1.0);
    float puddleMask = 0.0;
    float clearCoatWeight = 0.0;
    float clearCoatRough = 0.12;
    if (wet > 0.01) {
        float upFace = smoothstep(0.42, 0.85, geomN.y);
        float puddleNoise = pbrFbm(vWorldPos.xz * 0.72 + vec2(3.1, 7.4));
        puddleMask = smoothstep(mix(0.88, 0.34, wet), mix(0.95, 0.56, wet), puddleNoise) * upFace;
        // Flat calm water mirror inside puddles
        N = normalize(mix(N, geomN, puddleMask * 0.88));
        albedo *= mix(1.0, mix(0.56, 0.42, puddleMask), wet * (1.0 - metalness));
        roughness = mix(roughness, mix(0.26, 0.035, puddleMask), wet);
        clearCoatWeight = clamp(wet * (0.45 + 0.55 * puddleMask), 0.0, 1.0);
        clearCoatRough = mix(0.14, 0.022, puddleMask);
    }

    vec3 V = normalize(uCameraPos - vWorldPos);
    vec3 sunDir = normalize(uSunDir);
    float csmShadow = computeCsmShadowFactor(vWorldPos, geomN, sunDir);
    float contactShadow = (uShadowsEnabled == 1) ? computeContactShadow(vWorldPos, geomN, sunDir) : 1.0;
    float shadow = min(csmShadow, contactShadow);
    float cloudShadow = computeCloudShadowFactor(vWorldPos, sunDir);

    vec3 sunSpec = vec3(0.0);
    vec3 Lo = computePbrLight(
        N, V, albedo, roughness, metalness, clearCoatWeight, clearCoatRough,
        sunDir, uSunColor * uSunIntensity * 0.65, sunSpec
    ) * shadow * cloudShadow;
    vec3 LoSpecOnly = sunSpec * shadow * cloudShadow;

    // Project dual-octave Voronoi caustics onto opaque submerged geometry beneath visible water volumes
    if (uWaterVolumeCount > 0 && uTransmission < 0.35) {
        for (int w = 0; w < MAX_WATER_CAUSTIC_VOLUMES; w++) {
            if (w >= uWaterVolumeCount) break;
            vec4 bMin = uWaterBoundsMin[w];
            vec4 bMax = uWaterBoundsMax[w];
            if (bMin.w > 0.01 &&
                vWorldPos.x >= bMin.x && vWorldPos.x <= bMax.x &&
                vWorldPos.z >= bMin.z && vWorldPos.z <= bMax.z &&
                vWorldPos.y <= bMax.y + 0.14 && vWorldPos.y >= bMin.y - 0.12
            ) {
                float subDepth = max(bMax.y - vWorldPos.y, 0.0);
                vec2 caustUv = vWorldPos.xz + sunDir.xz * (subDepth * 0.42);
                float cPattern = evalDualVoronoiCaustics(caustUv, bMax.w, uTime);
                float upMask = clamp(geomN.y * 0.65 + 0.35, 0.15, 1.0);
                float depthFade = exp(-subDepth * 0.32);
                vec3 causticLight = uSunColor * max(uSunIntensity, 0.35) * cPattern * bMin.w * depthFade * upMask * (0.28 + 0.72 * shadow) * cloudShadow;
                Lo += albedo * causticLight * 0.42;
            }
        }
    }

    for (int i = 0; i < MAX_LOCAL_LIGHTS; i++) {
        if (i >= uLocalLightCount) break;
        vec3 toLight = uLocalLightPos[i] - vWorldPos;
        float dist = length(toLight);
        float maxDist = max(uLocalLightDistance[i], 0.1);
        if (dist < maxDist) {
            vec3 L = toLight / max(dist, 0.0001);
            float att = clamp(1.0 - pow(dist / maxDist, 2.0), 0.0, 1.0);
            att = (att * att) / max(1.0 + dist * dist * 0.25, 1.0);
            float spotShadow = 1.0;
            if (uLocalLightType[i] == 1) {
                float spotCos = dot(-L, normalize(uLocalLightDir[i]));
                float edge = smoothstep(uLocalLightCosAngle[i], uLocalLightCosAngle[i] + 0.12, spotCos);
                att *= edge;
                if (uShadowsEnabled == 1 && uSpotShadowCount > 0) {
                    if (i == uSpotShadowLightIdx0) {
                        spotShadow = computeSpotShadow(0, vWorldPos, geomN, L);
                    } else if (uSpotShadowCount > 1 && i == uSpotShadowLightIdx1) {
                        spotShadow = computeSpotShadow(1, vWorldPos, geomN, L);
                    }
                }
            }
            vec3 localSpec = vec3(0.0);
            Lo += computePbrLight(
                N, V, albedo, roughness, metalness, clearCoatWeight, clearCoatRough,
                L, uLocalLightColor[i] * (uLocalLightIntensity[i] * 0.18) * att, localSpec
            ) * spotShadow;
            LoSpecOnly += localSpec * spotShadow;
        }
    }

    // L1 Spherical Harmonics GI + Dynamic Hemisphere Sky + Box-Projected Prefiltered Cubemap IBL
    float hemiMix = N.y * 0.5 + 0.5;
    vec3 shIrradiance = evalShIrradiance(N);
    vec3 hemiColor = mix(uHemiGround, uHemiSky, hemiMix) * uHemiIntensity * 0.24;
    vec3 diffuseGi = mix(hemiColor, shIrradiance * 0.42 + hemiColor * 0.55, 0.72);
    if (uStormLightning > 0.01) {
        diffuseGi += vec3(0.65, 0.78, 1.0) * uStormLightning * (0.25 + 0.75 * hemiMix);
    }

    vec3 R = reflect(-V, N);
    float NdotV = max(dot(N, V), 0.001);
    vec3 F0 = mix(vec3(0.04), albedo, metalness);
    vec3 F_ibl = F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(1.0 - NdotV, 5.0);

    vec3 envRefl;
    if (uHasEnvCubemap == 1) {
        vec3 boxR = boxProjectDir(R, vWorldPos);
        vec3 cubeSample = textureLod(uEnvCubemap, boxR, roughness * 4.5).rgb;
        envRefl = pow(cubeSample, vec3(2.2)) * 2.0 * uEnvIntensity;
    } else {
        float reflMix = clamp(R.y * 0.5 + 0.5, 0.0, 1.0);
        envRefl = mix(uHemiGround, uHemiSky, reflMix) * (1.0 - roughness * 0.75) * uEnvIntensity;
    }

    // Clear-coat sharp IBL highlight on wet floors / puddles
    vec3 coatEnvRefl = vec3(0.0);
    if (clearCoatWeight > 0.01) {
        float fCoatIbl = (0.02 + 0.98 * pow(1.0 - NdotV, 5.0)) * clearCoatWeight;
        if (uHasEnvCubemap == 1) {
            vec3 boxR = boxProjectDir(R, vWorldPos);
            coatEnvRefl = pow(textureLod(uEnvCubemap, boxR, clearCoatRough * 4.5).rgb, vec3(2.2)) * 2.0 * uEnvIntensity * fCoatIbl;
        } else {
            coatEnvRefl = mix(uHemiGround, uHemiSky, clamp(R.y * 0.5 + 0.5, 0.0, 1.0)) * uEnvIntensity * fCoatIbl;
        }
    }

    // Specular occlusion from AO + directional shadow lift
    float specOccl = clamp(pow(NdotV + ao, exp2(-16.0 * roughness - 1.0)) - 1.0 + ao, 0.0, 1.0);
    vec3 ambient = (diffuseGi * albedo * (1.0 - metalness * 0.65) + vec3(uAmbientIntensity) * albedo) * ao
                 + envRefl * F_ibl * mix(0.68, 1.0, metalness) * specOccl
                 + coatEnvRefl * specOccl;

    vec3 color = ambient + Lo + uEmissive * uEmissiveIntensity;

    // Physically-based Refractive Transmissive Glass / Crystal (IOR + Chromatic Dispersion + Beer-Lambert tint)
    float trans = clamp(uTransmission, 0.0, 1.0);
    if (trans > 0.02) {
        float effIor = clamp(uIor, 1.0, 2.4);
        float f0Glass = pow((effIor - 1.0) / max(effIor + 1.0, 1.0), 2.0);
        float fGlass = f0Glass + (1.0 - f0Glass) * pow(max(1.0 - NdotV, 0.0001), 5.0);

        vec3 refractedScene = vec3(0.0);
        if (uHasRefraction == 1) {
            vec2 viewN = normalize(vec3((uViewProj * vec4(N, 0.0)).xy, 0.001)).xy;
            float camDistGlass = length(uCameraPos - vWorldPos);
            float iorOffset = (effIor - 1.0) * clamp(4.2 / max(camDistGlass, 0.9), 0.15, 1.0) * 0.068;
            vec2 baseShift = viewN * iorOffset;
            float disp = clamp(uDispersion, 0.0, 1.0) * 0.28;
            vec2 refrUvG = clamp(screenUv - baseShift, vec2(0.003), vec2(0.997));
            if (uQualityTier >= 2 && disp > 0.005) {
                vec2 refrUvR = clamp(screenUv - baseShift * (1.0 - disp), vec2(0.003), vec2(0.997));
                vec2 refrUvB = clamp(screenUv - baseShift * (1.0 + disp), vec2(0.003), vec2(0.997));
                refractedScene = vec3(
                    texture(uRefractionTex, refrUvR).r,
                    texture(uRefractionTex, refrUvG).g,
                    texture(uRefractionTex, refrUvB).b
                );
            } else {
                refractedScene = texture(uRefractionTex, refrUvG).rgb;
            }
        } else {
            refractedScene = envRefl * 0.55;
        }
        vec3 glassAbsorption = exp(-(vec3(1.0) - clamp(albedo, vec3(0.02), vec3(1.0))) * 1.15);
        vec3 sharpEnv = (uHasEnvCubemap == 1)
            ? pow(textureLod(uEnvCubemap, boxProjectDir(R, vWorldPos), roughness * 2.5).rgb, vec3(2.2)) * 2.15 * uEnvIntensity
            : envRefl;
        vec3 glassOut = refractedScene * glassAbsorption * (1.0 - fGlass * 0.85)
                      + sharpEnv * fGlass
                      + LoSpecOnly
                      + uEmissive * uEmissiveIntensity;
        color = mix(color, glassOut, trans);
    }

    // Hillaire Rayleigh + Mie Aerial Perspective blended with scene distance fog
    vec3 viewRay = normalize(vWorldPos - uCameraPos);
    float camDist = length(uCameraPos - vWorldPos);
    float fogFactor = clamp((camDist - uFogNear) / max(uFogFar - uFogNear, 1.0), 0.0, 1.0);
    float mu = clamp(dot(viewRay, sunDir), -1.0, 1.0);
    float mieAureole = pow(max(mu, 0.0001), 6.0) * 0.28 * max(uMieScale, 0.0);
    vec3 aerialSky = mix(uSkyHorizon, uSkyTop, clamp(viewRay.y * 0.5 + 0.5, 0.0, 1.0)) * (0.65 + 0.35 * max(uRayleighScale, 0.1));
    vec3 fogLinear = mix(pow(uFogColor, vec3(2.2)), aerialSky + uSunColor * mieAureole, 0.48);
    color = mix(color, fogLinear, fogFactor);

    if (uOutputLinearHdr == 1) {
        fragColor = vec4(max(color, vec3(0.0)), 1.0);
        return;
    }

    vec3 mapped = acesFilmic(color * uExposure);
    vec3 srgb = pow(mapped, vec3(1.0 / 2.2));
    fragColor = vec4(srgb, 1.0);
}
"""

    const val SSR_COMPOSITE_FRAGMENT = """#version 300 es
precision highp float;

uniform sampler2D uSceneHdrTex;
uniform sampler2D uSceneDepthTex;
uniform sampler2D uSceneNormalTex;
uniform mat4 uViewProj;
uniform mat4 uInvViewProj;
uniform vec3 uCameraPos;
uniform float uExposure;
uniform float uSsrStrength;

in vec2 vUv;
out vec4 fragColor;

vec3 worldPosFromDepth(vec2 uv, float depth) {
    vec4 ndc = vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 wp = uInvViewProj * ndc;
    return wp.xyz / max(abs(wp.w), 0.0001);
}

vec3 acesFilmic(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec3 hdr = texture(uSceneHdrTex, vUv).rgb;
    float depth = texture(uSceneDepthTex, vUv).r;
    vec4 normGloss = texture(uSceneNormalTex, vUv);
    float gloss = normGloss.a;

    // Optional SSR on glossy surfaces (roughness < 0.55)
    if (uSsrStrength > 0.01 && depth < 0.9995 && gloss > 0.45) {
        vec3 P = worldPosFromDepth(vUv, depth);
        vec3 N = normalize(normGloss.xyz * 2.0 - 1.0);
        vec3 V = normalize(uCameraPos - P);
        vec3 R = reflect(-V, N);
        float NdotV = clamp(dot(N, V), 0.02, 1.0);
        float fresnel = 0.04 + 0.96 * pow(1.0 - NdotV, 5.0);

        vec3 hitColor = vec3(0.0);
        float hitWeight = 0.0;
        float stepSize = 0.35;
        vec3 rayPos = P + N * 0.04;

        for (int i = 1; i <= 10; i++) {
            rayPos += R * stepSize;
            stepSize *= 1.18;
            vec4 clip = uViewProj * vec4(rayPos, 1.0);
            if (clip.w <= 0.001) break;
            vec3 ndc = clip.xyz / clip.w;
            vec2 suv = ndc.xy * 0.5 + 0.5;
            if (suv.x < 0.01 || suv.x > 0.99 || suv.y < 0.01 || suv.y > 0.99) break;
            float rayDepth = ndc.z * 0.5 + 0.5;
            if (rayDepth > 0.9995) break;
            float sDepth = texture(uSceneDepthTex, suv).r;
            float diff = rayDepth - sDepth;
            if (diff > 0.0002 && diff < 0.018 && sDepth < 0.9995) {
                vec2 edgeFade = smoothstep(vec2(0.01), vec2(0.10), suv) * (1.0 - smoothstep(vec2(0.90), vec2(0.99), suv));
                hitColor = texture(uSceneHdrTex, suv).rgb;
                hitWeight = edgeFade.x * edgeFade.y * (1.0 - float(i) / 11.0);
                break;
            }
        }
        float blend = hitWeight * smoothstep(0.45, 0.92, gloss) * clamp(fresnel * 1.45, 0.08, 0.85) * uSsrStrength;
        hdr = mix(hdr, hitColor, clamp(blend, 0.0, 0.65));
    }

    vec3 mapped = acesFilmic(hdr * uExposure);
    vec3 srgb = pow(mapped, vec3(1.0 / 2.2));
    fragColor = vec4(srgb, 1.0);
}
"""

    const val UNLIT_VERTEX = """#version 300 es
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aColor;
uniform mat4 uMVP;
uniform float uUseUniformColor;
uniform vec4 uColor;
out vec4 vColor;
void main() {
    vColor = uUseUniformColor > 0.5 ? uColor : vec4(aColor, 1.0);
    gl_Position = uMVP * vec4(aPosition, 1.0);
}
"""

    const val UNLIT_FRAGMENT = """#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 fragColor;
void main() {
    fragColor = vColor;
}
"""

    private const val WATER_SIM_CODEC_GLSL = """
vec4 decodeWaterState(vec4 raw, int isFloatSim) {
    if (isFloatSim == 1) return raw;
    return vec4((raw.rgb - 0.5) * 3.0, raw.a);
}

vec4 encodeWaterState(vec4 st, int isFloatSim) {
    vec4 clamped = vec4(clamp(st.rgb, vec3(-1.35), vec3(1.35)), clamp(st.a, 0.0, 1.0));
    if (isFloatSim == 1) return clamped;
    return vec4(clamp(clamped.rgb / 3.0 + 0.5, 0.0, 1.0), clamped.a);
}

float evalColliderFootprint(
    vec2 uv,
    vec4 rect,
    vec4 dirInfo,
    out float aheadSign,
    out float distNorm
) {
    vec2 d = uv - rect.xy;
    float c = dirInfo.x;
    float s = dirInfo.y;
    vec2 localD = vec2(d.x * c + d.y * s, -d.x * s + d.y * c);
    vec2 halfExt = max(rect.zw, vec2(0.015));
    vec2 q = localD / halfExt;
    if (dirInfo.z > 0.5) {
        distNorm = length(q);
    } else {
        distNorm = max(abs(q.x), abs(q.y));
    }
    aheadSign = dot(d, normalize(max(abs(d), vec2(0.0001))));
    return 1.0 - smoothstep(0.68, 1.32, distNorm);
}
"""

    const val WATER_SWE_FLUX_FRAGMENT = """#version 300 es
precision highp float;
precision highp int;

#define MAX_WATER_INTERACTORS 8
#define MAX_DROP_IMPACTS 32

uniform sampler2D uStateTex;
uniform int uGridSize;
uniform int uIsFloatSim;
uniform float uDt;
uniform float uWaveCoupling;
uniform float uFluxDamping;
uniform float uTime;
uniform vec2 uCurrentVel;
uniform float uTurbulence;
uniform int uObjCount;
uniform vec4 uObjRect[MAX_WATER_INTERACTORS]; // centerU, centerV, halfU, halfV
uniform vec4 uObjDir[MAX_WATER_INTERACTORS];  // cosT, sinT, isRadial, submergence
uniform vec4 uObjVel[MAX_WATER_INTERACTORS];  // velU, velV, verticalImpulse, worldSpeed
uniform vec4 uObjWake[MAX_WATER_INTERACTORS]; // wakeScale, impactEnergy, thicknessScale, speedNorm
uniform int uDropCount;
uniform vec3 uDrops[MAX_DROP_IMPACTS];        // u, v, pulseAmplitude

in vec2 vUv;
out vec4 fragColor;
""" + WATER_SIM_CODEC_GLSL + """
vec4 fetchCell(ivec2 ij) {
    ivec2 c = clamp(ij, ivec2(0), ivec2(uGridSize - 1));
    return decodeWaterState(texelFetch(uStateTex, c, 0), uIsFloatSim);
}

void main() {
    ivec2 ij = clamp(ivec2(floor(gl_FragCoord.xy)), ivec2(0), ivec2(uGridSize - 1));
    vec4 stC = fetchCell(ij);
    vec4 stR = fetchCell(ij + ivec2(1, 0));
    vec4 stU = fetchCell(ij + ivec2(0, 1));

    float etaC = stC.r;
    float etaR = stR.r;
    float etaU = stU.r;

    vec2 cellUv = (vec2(ij) + 0.5) / float(uGridSize);
    // Sponge damping near cube walls prevents chaotic reflected interference waves across the pool
    float edgeDist = min(min(cellUv.x, 1.0 - cellUv.x), min(cellUv.y, 1.0 - cellUv.y));
    float sponge = mix(0.84, 1.0, smoothstep(0.0, 0.09, edgeDist));

    float qx = stC.g * uFluxDamping * sponge - uWaveCoupling * (etaR - etaC);
    float qz = stC.b * uFluxDamping * sponge - uWaveCoupling * (etaU - etaC);

    // Directional current + smooth multi-angle ocean eddies ONLY for turbulent/ocean presets (never checkerboard on Calm Lake)
    float edgeFade = smoothstep(0.0, 0.10, edgeDist);
    float activeTurb = max(uTurbulence - 0.04, 0.0);
    if (activeTurb > 0.001 || length(uCurrentVel) > 0.01) {
        float w1 = sin(dot(cellUv, vec2(11.0, 5.0)) - uTime * 2.6);
        float w2 = sin(dot(cellUv, vec2(-7.0, 13.0)) - uTime * 3.1);
        float w3 = sin(dot(cellUv, vec2(17.0, -9.0)) + uTime * 2.2);
        qx += (uCurrentVel.x * 0.16 + (w1 * 0.55 + w3 * 0.45) * activeTurb * 0.14) * edgeFade * uDt;
        qz += (uCurrentVel.y * 0.16 + (w2 * 0.55 - w3 * 0.45) * activeTurb * 0.14) * edgeFade * uDt;
    }

    if (ij.x >= uGridSize - 1) qx = 0.0;
    if (ij.y >= uGridSize - 1) qz = 0.0;

    for (int i = 0; i < MAX_WATER_INTERACTORS; i++) {
        if (i >= uObjCount) break;
        float dummyAhead;
        float distNorm;
        float w = evalColliderFootprint(cellUv, uObjRect[i], uObjDir[i], dummyAhead, distNorm);
        float sub = uObjDir[i].w;
        vec2 vel = uObjVel[i].xy;
        float vertImpulse = uObjVel[i].z;
        float speed = length(vel);
        float wakeScale = uObjWake[i].x;
        float impactEnergy = uObjWake[i].y;
        float thicknessScale = uObjWake[i].z;

        // Radial outward flux surge when an object plunges/falls into water (scales with speed, height, thickness, size)
        if (impactEnergy > 0.04 || abs(vertImpulse) > 0.06) {
            vec2 relC = cellUv - uObjRect[i].xy;
            float rLen = length(relC);
            if (rLen > 0.002 && distNorm < 2.2) {
                vec2 outDir = relC / rLen;
                float ringMask = exp(-pow((distNorm - 1.05) * mix(1.9, 1.15, clamp(thicknessScale * 0.35, 0.0, 1.0)), 2.0));
                float plungePush = (vertImpulse * 0.65 + impactEnergy * 1.35) * ringMask * sub * uDt * 1.45;
                qx += outDir.x * plungePush;
                qz += outDir.y * plungePush;
            }
        }

        if (speed > 0.01 && wakeScale > 0.01) {
            vec2 moveDir = vel / speed;
            vec2 sideDir = vec2(-moveDir.y, moveDir.x);
            vec2 rel = cellUv - uObjRect[i].xy;

            // Project collider local axes onto motion frame so V-wake always parts accurately at mid-hull
            vec2 axisX = uObjDir[i].xy;
            vec2 axisZ = vec2(-axisX.y, axisX.x);
            float halfL = max(abs(dot(axisX, moveDir)) * uObjRect[i].z + abs(dot(axisZ, moveDir)) * uObjRect[i].w, 0.02);
            float halfW = max(abs(dot(axisX, sideDir)) * uObjRect[i].z + abs(dot(axisZ, sideDir)) * uObjRect[i].w, 0.02);

            float aheadNorm = clamp(dot(rel, moveDir) / halfL, -1.6, 1.6);
            float latNorm = dot(rel, sideDir) / halfW;

            // Clean symmetric outward fluid parting strictly at the moving hull (bow -> mid-hull -> stern)
            float alongHull = smoothstep(1.15, 0.42, aheadNorm) * smoothstep(-1.05, -0.25, aheadNorm);
            float flankZone = smoothstep(0.15, 0.72, abs(latNorm)) * exp(-max(abs(latNorm) - 1.05, 0.0) * 1.55);
            float latPush = sign(latNorm) * alongHull * flankZone * min(speed, 2.4) * wakeScale * sub * uDt * 2.15;
            float fwdPush = w * 0.85 * wakeScale * sub * uDt * 2.10;

            qx += vel.x * fwdPush + sideDir.x * latPush;
            qz += vel.y * fwdPush + sideDir.y * latPush;
        } else if (w > 0.01) {
            qx = mix(qx, 0.0, w * 0.45 * sub);
            qz = mix(qz, 0.0, w * 0.45 * sub);
        }
    }

    // Radial outward flux pulse from colliding 3D icosphere droplets -> crisp circular mini-waves
    for (int d = 0; d < MAX_DROP_IMPACTS; d++) {
        if (d >= uDropCount) break;
        vec2 delta = cellUv - uDrops[d].xy;
        float dLen = length(delta);
        float r = dLen * float(uGridSize);
        if (r > 0.06 && r < 5.0) {
            vec2 rDir = delta / max(dLen, 0.0001);
            float ringPulse = exp(-pow(r - 1.35, 2.0) * 0.90) * uDrops[d].z * 0.58;
            qx += rDir.x * ringPulse;
            qz += rDir.y * ringPulse;
        }
    }

    if (ij.x >= uGridSize - 1) qx = 0.0;
    if (ij.y >= uGridSize - 1) qz = 0.0;

    fragColor = encodeWaterState(vec4(stC.r, qx, qz, stC.a), uIsFloatSim);
}
"""

    const val WATER_SWE_HEIGHT_FRAGMENT = """#version 300 es
precision highp float;
precision highp int;

#define MAX_WATER_INTERACTORS 8
#define MAX_DROP_IMPACTS 32
#define MAX_WAKE_NODES 24

uniform sampler2D uStateTex;
uniform int uGridSize;
uniform int uIsFloatSim;
uniform float uDt;
uniform float uDivergenceCoeff;
uniform float uHeightDamping;
uniform float uFoamDecay;
uniform float uTime;
uniform vec2 uCurrentVel;
uniform float uTurbulence;
uniform float uSwellAmp;
uniform int uObjCount;
uniform vec4 uObjRect[MAX_WATER_INTERACTORS];
uniform vec4 uObjDir[MAX_WATER_INTERACTORS];
uniform vec4 uObjVel[MAX_WATER_INTERACTORS];
uniform vec4 uObjWake[MAX_WATER_INTERACTORS]; // wakeScale, impactEnergy, thicknessScale, speedNorm
uniform int uWakeCount;
uniform vec4 uWakePosDir[MAX_WAKE_NODES];     // u, v, moveU, moveV
uniform vec4 uWakeShape[MAX_WAKE_NODES];      // halfW, armSpread, strength, ageNorm
uniform int uDropCount;
uniform vec3 uDrops[MAX_DROP_IMPACTS]; // u, v, strength

in vec2 vUv;
out vec4 fragColor;
""" + WATER_SIM_CODEC_GLSL + """
vec4 fetchCell(ivec2 ij) {
    ivec2 c = clamp(ij, ivec2(0), ivec2(uGridSize - 1));
    return decodeWaterState(texelFetch(uStateTex, c, 0), uIsFloatSim);
}

void main() {
    ivec2 ij = clamp(ivec2(floor(gl_FragCoord.xy)), ivec2(0), ivec2(uGridSize - 1));
    vec4 stC = fetchCell(ij);
    float qxL = (ij.x > 0) ? fetchCell(ij + ivec2(-1, 0)).g : 0.0;
    float qzD = (ij.y > 0) ? fetchCell(ij + ivec2(0, -1)).b : 0.0;

    vec2 cellUv = (vec2(ij) + 0.5) / float(uGridSize);
    float edgeDist = min(min(cellUv.x, 1.0 - cellUv.x), min(cellUv.y, 1.0 - cellUv.y));
    float sponge = mix(0.86, 1.0, smoothstep(0.0, 0.09, edgeDist));

    float divQ = (stC.g - qxL) + (stC.b - qzD);
    float eta = stC.r * uHeightDamping * sponge - uDivergenceCoeff * divQ;
    float foam = clamp(stC.a * uFoamDecay, 0.0, 1.0);

    // Directional Gerstner-like ambient swells ONLY when preset has swell/turbulence (keeps Calm Lake clean & serene)
    float edgeFade = smoothstep(0.0, 0.08, edgeDist);
    float activeSwell = max(uSwellAmp - 0.05, 0.0);
    float activeTurb = max(uTurbulence - 0.04, 0.0);
    if (activeSwell > 0.001 || activeTurb > 0.001) {
        vec2 curDir = (length(uCurrentVel) > 0.01) ? normalize(uCurrentVel) : vec2(0.86, 0.51);
        vec2 crossDir = vec2(-curDir.y, curDir.x);
        vec2 d1 = normalize(curDir * 0.92 + crossDir * 0.38);
        vec2 d2 = normalize(curDir * 0.72 - crossDir * 0.69);
        vec2 d3 = normalize(curDir * 0.45 + crossDir * 0.89);
        float swell = (sin(dot(cellUv, d1) * 11.5 - uTime * 2.2) * 0.55
                    + sin(dot(cellUv, d2) * 16.5 - uTime * 2.8) * 0.30
                    + sin(dot(cellUv, d3) * 23.0 - uTime * 3.4) * 0.15) * activeSwell;
        float chop = (sin(dot(cellUv, vec2(19.0, 13.0)) - uTime * 4.2) * 0.5
                    + sin(dot(cellUv, vec2(-14.0, 21.0)) + uTime * 3.7) * 0.5) * activeTurb;
        eta += (swell + chop * 0.35) * edgeFade * uDt * 1.45;
        if (activeTurb > 0.12) {
            foam += smoothstep(0.22, 0.65, chop) * activeTurb * edgeFade * uDt * 0.32;
        }
    }

    for (int i = 0; i < MAX_WATER_INTERACTORS; i++) {
        if (i >= uObjCount) break;
        float dummyAhead;
        float distNorm;
        float w = evalColliderFootprint(cellUv, uObjRect[i], uObjDir[i], dummyAhead, distNorm);
        float sub = uObjDir[i].w;
        vec2 vel = uObjVel[i].xy;
        float vertImpulse = uObjVel[i].z;
        float speed = length(vel);
        float wakeScale = uObjWake[i].x;
        float impactEnergy = uObjWake[i].y;
        float thicknessScale = uObjWake[i].z;
        float speedNorm = uObjWake[i].w;

        // Ring splash crown when an object falls or plunges into water (height & thickness scale with object & fall)
        float crownRadius = 1.06 + clamp(thicknessScale - 0.5, 0.0, 2.0) * 0.10;
        float ringSharpness = mix(2.35, 1.30, clamp((thicknessScale - 0.45) * 0.45, 0.0, 1.0));
        float ring = exp(-pow((distNorm - crownRadius) * ringSharpness, 2.0));
        if (impactEnergy > 0.03 || abs(vertImpulse) > 0.04) {
            float plungeForce = vertImpulse + impactEnergy * 1.15;
            eta += (-w * (1.05 + impactEnergy * 0.35) + ring * (1.05 + impactEnergy * 0.55)) * plungeForce * sub * uDt * 2.25;
            float plungeFoam = clamp(smoothstep(0.42, 1.65, abs(vertImpulse)) + impactEnergy * 0.85, 0.0, 1.2);
            foam += (w * 0.32 + ring * 0.88) * plungeFoam * uDt * 1.75;
        }

        // Front of wake STRICTLY locked to the moving hull itself (zero phantom tail behind stationary/slightly nudged objects)
        if (speed > 0.01 && wakeScale > 0.01) {
            vec2 moveDir = vel / speed;
            vec2 sideDir = vec2(-moveDir.y, moveDir.x);
            vec2 rel = cellUv - uObjRect[i].xy;

            vec2 axisX = uObjDir[i].xy;
            vec2 axisZ = vec2(-axisX.y, axisX.x);
            float halfL = max(abs(dot(axisX, moveDir)) * uObjRect[i].z + abs(dot(axisZ, moveDir)) * uObjRect[i].w, 0.02);
            float halfW = max(abs(dot(axisX, sideDir)) * uObjRect[i].z + abs(dot(axisZ, sideDir)) * uObjRect[i].w, 0.02);

            float aheadNorm = clamp(dot(rel, moveDir) / halfL, -1.8, 1.8);
            float latNorm = dot(rel, sideDir) / halfW;

            float hullMask = smoothstep(1.18, 0.35, aheadNorm) * smoothstep(-1.45, -0.75, aheadNorm);

            // 1. Crisp narrow bow split right at the prow (+0.82)
            float bowSplit = exp(-pow(aheadNorm - 0.82, 2.0) * 3.8) * exp(-latNorm * latNorm * 2.4);

            // 2. Symmetric mid-hull 3D curling shoulder ridges ("ao meio do barco") hugging the hull flanks
            float midArmLat = 0.96 + max(0.32 - aheadNorm, 0.0) * 0.32;
            float midArmDist = abs(abs(latNorm) - midArmLat);
            float midShoulder = smoothstep(0.75, 0.12, aheadNorm)
                              * smoothstep(-1.35, -0.45, aheadNorm)
                              * exp(-midArmDist * midArmDist * 2.5);

            // 3. Immediate stern trough cavity behind the hull
            float hullTrough = smoothstep(0.05, -0.42, aheadNorm)
                             * smoothstep(-1.55, -0.95, aheadNorm)
                             * exp(-latNorm * latNorm * 1.15);

            float waveAmp = clamp(speed * 1.65, 0.0, 2.8) * wakeScale * sub * uDt * 6.0 * hullMask;
            eta += (bowSplit * 0.62 + midShoulder * 1.48 - hullTrough * 0.82) * waveAmp;

            // Speed-mapped frothy collar hugging mid-hull flanks & immediate stern while moving
            if (speedNorm > 0.01) {
                float midCollar = smoothstep(0.52, 0.06, aheadNorm)
                                * smoothstep(-1.30, -0.42, aheadNorm)
                                * exp(-pow(abs(latNorm) - 1.04, 2.0) * 3.8);
                float sternBoil = smoothstep(-0.20, -0.70, aheadNorm)
                                * smoothstep(-1.45, -0.95, aheadNorm)
                                * exp(-latNorm * latNorm * mix(3.4, 1.35, speedNorm));
                float speedIntensity = pow(speedNorm, 1.20) * wakeScale;
                foam += (bowSplit * 0.28 + midCollar * 1.30 + sternBoil * 1.15) * speedIntensity * sub * uDt * 5.4;
            }
        }
    }

    // Real path-tracked 3D Kelvin wake formation & foam left ONLY where the object actually traveled
    // (stops when object stops, fades from back to front, with diverging V-cusps & transverse crescents)
    if (uWakeCount > 0) {
        float maxTrailCrest = 0.0;
        float maxTrailTrough = 0.0;
        float maxTrailTransverse = 0.0;
        float maxTrailFoam = 0.0;
        for (int n = 0; n < MAX_WAKE_NODES; n++) {
            if (n >= uWakeCount) break;
            vec2 nPos = uWakePosDir[n].xy;
            vec2 nDir = uWakePosDir[n].zw;
            vec2 nSide = vec2(-nDir.y, nDir.x);
            float halfW = uWakeShape[n].x;
            float armSpread = uWakeShape[n].y;
            float strength = uWakeShape[n].z;
            float ageNorm = uWakeShape[n].w;

            vec2 d = cellUv - nPos;
            float armOffset = halfW * 0.96 + armSpread;
            float maxR = armOffset + halfW * 1.55 + 0.10;
            if (dot(d, d) > maxR * maxR) continue;

            float along = dot(d, nDir);
            float lat = dot(d, nSide);
            float alongSig = max(halfW * 1.30, 0.042);
            float alongWeight = exp(-(along * along) / (alongSig * alongSig));

            float armSig = max(halfW * (0.44 + 0.34 * ageNorm), 0.022);
            float armDist = abs(abs(lat) - armOffset) / armSig;
            float vCrestBase = exp(-armDist * armDist * 2.15);

            // Kelvin diverging cusp echelon feathering along the V-arms + secondary outer wave train
            float cuspPhase = abs(lat) * 28.0 - along * 15.0;
            float featherMod = 0.84 + 0.22 * cos(cuspPhase);
            float outerArmDist = abs(abs(lat) - (armOffset + armSig * 1.45)) / (armSig * 0.82);
            float outerCrest = exp(-outerArmDist * outerArmDist * 2.4) * 0.34 * (1.0 - ageNorm * 0.45);
            float vCrest = vCrestBase * featherMod + outerCrest;

            // Inner Kelvin depressed trough + curved transverse crescent wavelets behind the stern
            float troughSig = max(halfW * (0.94 + 0.26 * ageNorm), 0.026);
            float trough = exp(-pow(lat / troughSig, 2.0) * 1.15) * (1.0 - ageNorm * 0.32);
            float innerWedge = smoothstep(armOffset * 1.06, armOffset * 0.28, abs(lat));
            float arcCoord = along - (lat * lat) / max(armOffset * 1.8, 0.06);
            float transverseWave = cos(arcCoord * 36.0) * innerWedge * (1.0 - ageNorm * 0.50);

            // Narrow turbulent prop-wash spine behind the stern while leaving inner trough darker aerated turquoise
            float sternSpine = exp(-pow(lat / max(halfW * (0.44 + 0.18 * ageNorm), 0.018), 2.0)) * (1.0 - ageNorm * 0.35);

            // Normal constant rear fade: 1.0 near moving object, smoothly reaching 0.0 at the oldest back segment
            float fade = pow(clamp(1.0 - ageNorm, 0.0, 1.0), 1.45);
            float wNode = alongWeight * fade * strength;

            maxTrailCrest = max(maxTrailCrest, vCrest * wNode);
            maxTrailTrough = max(maxTrailTrough, trough * wNode);
            maxTrailTransverse = max(maxTrailTransverse, max(transverseWave, 0.0) * wNode);
            maxTrailFoam = max(maxTrailFoam, (vCrestBase * 0.94 + sternSpine * 0.56) * wNode);
        }

        if (maxTrailCrest > 0.002 || maxTrailTrough > 0.002) {
            float targetTrailEta = maxTrailCrest * 0.90 + maxTrailTransverse * 0.20 - maxTrailTrough * 0.42;
            float trailDrive = clamp(max(maxTrailCrest, maxTrailTrough) * 1.45, 0.0, 1.0);
            eta += clamp(targetTrailEta - eta, -0.36, 0.54) * clamp(uDt * 9.5, 0.0, 0.55) * trailDrive;
            foam += maxTrailFoam * uDt * 2.35;
        }
    }

    // Breaking crest whitecaps only on genuinely steep energetic crests
    foam += smoothstep(0.38, 0.84, eta) * uDt * 0.34;

    // Circular mini-waves spawned where 3D icosphere splash droplets collide with the water surface
    for (int d = 0; d < MAX_DROP_IMPACTS; d++) {
        if (d >= uDropCount) break;
        float dist = length(cellUv - uDrops[d].xy);
        float r = dist * float(uGridSize);
        if (r < 6.0) {
            float gauss = exp(-r * r * 0.46);
            float rim = exp(-pow(r - 2.10, 2.0) * 0.86);
            eta += (-gauss * 0.70 + rim * 0.84) * uDrops[d].z;
            foam += rim * smoothstep(0.12, 0.24, abs(uDrops[d].z)) * 0.12;
        }
    }

    foam = clamp(foam, 0.0, 1.0);
    fragColor = encodeWaterState(vec4(eta, stC.g, stC.b, foam), uIsFloatSim);
}
"""

    const val WATER_VERTEX = """#version 300 es
precision highp float;
precision highp int;
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aTexCoord;

uniform mat4 uModel;
uniform mat4 uViewProj;
uniform sampler2D uWaterSimTex;
uniform int uGridSize;
uniform int uIsFloatSim;
uniform float uWaveHeight;
uniform float uWaterScaleY;

out vec3 vWorldPos;
out vec3 vLocalPos;
out vec3 vBaseNormal;
out vec2 vTexCoord;
out float vIsTopSurface;

float decodeEta(vec4 raw) {
    return (uIsFloatSim == 1) ? raw.r : (raw.r - 0.5) * 3.0;
}

float sampleEtaBilinear(vec2 uv) {
    vec2 f = clamp(uv, vec2(0.0), vec2(1.0)) * float(uGridSize - 1);
    ivec2 i0 = ivec2(floor(f));
    ivec2 i1 = min(i0 + ivec2(1), ivec2(uGridSize - 1));
    vec2 t = f - vec2(i0);
    float e00 = decodeEta(texelFetch(uWaterSimTex, i0, 0));
    float e10 = decodeEta(texelFetch(uWaterSimTex, ivec2(i1.x, i0.y), 0));
    float e01 = decodeEta(texelFetch(uWaterSimTex, ivec2(i0.x, i1.y), 0));
    float e11 = decodeEta(texelFetch(uWaterSimTex, i1, 0));
    return mix(mix(e00, e10, t.x), mix(e01, e11, t.x), t.y);
}

void main() {
    vec3 pos = aPosition;
    if (pos.y > 0.49) {
        float eps = 1.0 / float(uGridSize);
        float eta = sampleEtaBilinear(aTexCoord);
        float eL = sampleEtaBilinear(aTexCoord - vec2(eps, 0.0));
        float eR = sampleEtaBilinear(aTexCoord + vec2(eps, 0.0));
        float eD = sampleEtaBilinear(aTexCoord - vec2(0.0, eps));
        float eU = sampleEtaBilinear(aTexCoord + vec2(0.0, eps));
        float localDisp = clamp((eta * uWaveHeight) / max(uWaterScaleY, 0.12), -0.55, 1.15);
        pos.y += localDisp;

        // Edge-safe trochoidal/Gerstner horizontal crest pinching (zero shift at boundary walls keeps cube watertight)
        float edgeDist = min(min(aTexCoord.x, 1.0 - aTexCoord.x), min(aTexCoord.y, 1.0 - aTexCoord.y));
        float edgeSafe = smoothstep(0.0, 0.06, edgeDist);
        vec2 gradEta = vec2(eR - eL, eU - eD) * float(uGridSize) * 0.5;
        vec2 pinch = clamp(gradEta * (uWaveHeight * 0.015), vec2(-0.012), vec2(0.012)) * edgeSafe;
        pos.xz += pinch;
    }
    vec4 worldPos = uModel * vec4(pos, 1.0);
    vWorldPos = worldPos.xyz;
    vLocalPos = pos;
    vBaseNormal = normalize(mat3(transpose(inverse(uModel))) * aNormal);
    vTexCoord = aTexCoord;
    vIsTopSurface = step(0.5, aNormal.y);
    gl_Position = uViewProj * worldPos;
}
"""

    const val WATER_BUOYANCY_DOWNSAMPLE_FRAGMENT = """#version 300 es
precision highp float;
precision highp int;

uniform sampler2D uStateTex;
uniform int uGridSize;
uniform int uIsFloatSim;
uniform int uSampleSize;

in vec2 vUv;
out vec4 fragColor;

float decodeEta(vec4 raw) {
    return (uIsFloatSim == 1) ? raw.r : (raw.r - 0.5) * 3.0;
}

void main() {
    ivec2 outIj = clamp(ivec2(floor(gl_FragCoord.xy)), ivec2(0), ivec2(uSampleSize - 1));
    int stepSize = max(uGridSize / max(uSampleSize, 1), 1);
    ivec2 baseIj = outIj * stepSize;
    float sumEta = 0.0;
    float count = 0.0;
    for (int oy = 0; oy < 4; oy++) {
        for (int ox = 0; ox < 4; ox++) {
            ivec2 srcIj = clamp(baseIj + ivec2(ox * max(stepSize / 4, 1), oy * max(stepSize / 4, 1)), ivec2(0), ivec2(uGridSize - 1));
            sumEta += decodeEta(texelFetch(uStateTex, srcIj, 0));
            count += 1.0;
        }
    }
    float avgEta = sumEta / max(count, 1.0);
    fragColor = vec4(clamp(avgEta / 3.0 + 0.5, 0.0, 1.0), 0.0, 0.0, 1.0);
}
"""

    const val WATER_FRAGMENT = """#version 300 es
precision highp float;
precision highp int;

#define MAX_WATER_LOCAL_LIGHTS 4

uniform vec3 uCameraPos;
uniform vec3 uBaseColor;
uniform vec3 uWaterScale;
uniform mat4 uModel;
uniform mat4 uView;
uniform float uTime;
uniform float uWaveHeight;
uniform float uWaterClarity;
uniform float uWaterRoughness;
uniform float uCausticIntensity;
uniform float uCausticScale;
uniform int uQualityTier;
uniform float uSelected;
uniform float uExposure;
uniform int uOutputLinearHdr;

uniform sampler2D uWaterSimTex;
uniform int uGridSize;
uniform int uIsFloatSim;

// Screen-space refraction (captured opaque scene color & depth)
uniform sampler2D uRefractionTex;
uniform sampler2D uRefractionDepthTex;
uniform int uHasRefraction;
uniform vec2 uViewportSize;
uniform float uNearPlane;
uniform float uFarPlane;

// Lighting & IBL
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform float uSunIntensity;
uniform vec3 uHemiSky;
uniform vec3 uHemiGround;
uniform float uHemiIntensity;
uniform vec3 uSh0;
uniform vec3 uSh1X;
uniform vec3 uSh1Y;
uniform vec3 uSh1Z;
uniform samplerCube uEnvCubemap;
uniform int uHasEnvCubemap;
uniform vec3 uSkyTop;
uniform vec3 uSkyHorizon;
uniform float uRayleighScale;
uniform float uMieScale;
uniform vec3 uFogColor;
uniform float uFogNear;
uniform float uFogFar;

uniform int uLocalLightCount;
uniform vec3 uLocalLightPos[MAX_WATER_LOCAL_LIGHTS];
uniform vec3 uLocalLightColor[MAX_WATER_LOCAL_LIGHTS];
uniform float uLocalLightIntensity[MAX_WATER_LOCAL_LIGHTS];
uniform float uLocalLightDistance[MAX_WATER_LOCAL_LIGHTS];
uniform int uLocalLightType[MAX_WATER_LOCAL_LIGHTS];
uniform vec3 uLocalLightDir[MAX_WATER_LOCAL_LIGHTS];
uniform float uLocalLightCosAngle[MAX_WATER_LOCAL_LIGHTS];

in vec3 vWorldPos;
in vec3 vLocalPos;
in vec3 vBaseNormal;
in vec2 vTexCoord;
in float vIsTopSurface;

out vec4 fragColor;

vec4 decodeWater(vec4 raw) {
    if (uIsFloatSim == 1) return raw;
    return vec4((raw.rgb - 0.5) * 3.0, raw.a);
}

vec4 sampleWaterBilinear(vec2 uv) {
    vec2 f = clamp(uv, vec2(0.0), vec2(1.0)) * float(uGridSize - 1);
    ivec2 i0 = ivec2(floor(f));
    ivec2 i1 = min(i0 + ivec2(1), ivec2(uGridSize - 1));
    vec2 t = f - vec2(i0);
    vec4 s00 = decodeWater(texelFetch(uWaterSimTex, i0, 0));
    vec4 s10 = decodeWater(texelFetch(uWaterSimTex, ivec2(i1.x, i0.y), 0));
    vec4 s01 = decodeWater(texelFetch(uWaterSimTex, ivec2(i0.x, i1.y), 0));
    vec4 s11 = decodeWater(texelFetch(uWaterSimTex, i1, 0));
    return mix(mix(s00, s10, t.x), mix(s01, s11, t.x), t.y);
}

float linearizeDepth(float depth) {
    float zNdc = depth * 2.0 - 1.0;
    return (2.0 * uNearPlane * uFarPlane) / max(uFarPlane + uNearPlane - zNdc * (uFarPlane - uNearPlane), 0.0001);
}

vec3 evalShIrradiance(vec3 N) {
    vec3 irr = uSh0 + uSh1Y * N.y + uSh1Z * N.z + uSh1X * N.x;
    return max(irr, vec3(0.0));
}

// Cook-Torrance GGX specular BRDF for dielectric water (IOR 1.333 -> F0 = 0.02)
vec3 evalWaterPbrSpecular(vec3 N, vec3 V, vec3 L, float roughness, vec3 lightRadiance) {
    float NdotL = max(dot(N, L), 0.0);
    if (NdotL <= 0.0) return vec3(0.0);
    vec3 H = normalize(V + L);
    float NdotV = max(dot(N, V), 0.001);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);

    vec3 F0 = vec3(0.02);
    vec3 F = F0 + (1.0 - F0) * pow(max(1.0 - VdotH, 0.0001), 5.0);

    float a = max(roughness * roughness, 0.0022);
    float a2 = a * a;
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D = a2 / max(3.14159265 * denom * denom, 0.00002);

    float k = (roughness + 1.0);
    k = (k * k) / 8.0;
    float G1 = NdotV / (NdotV * (1.0 - k) + k);
    float G2 = NdotL / (NdotL * (1.0 - k) + k);
    vec3 spec = (D * G1 * G2 * F) / max(4.0 * NdotV * NdotL, 0.001);
    return spec * lightRadiance * NdotL;
}

vec3 acesFilmic(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

float waterHash21(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float waterValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = waterHash21(i);
    float b = waterHash21(i + vec2(1.0, 0.0));
    float c = waterHash21(i + vec2(0.0, 1.0));
    float d = waterHash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float waterFoamFbm(vec2 p) {
    float v = 0.0;
    float amp = 0.52;
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 3; i++) {
        v += amp * waterValueNoise(p);
        p = rot * p * 2.12 + vec2(13.7, 7.3);
        amp *= 0.48;
    }
    return v;
}

vec2 waterHash22(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

float waterVoronoiCausticOctave(vec2 p, float tShift) {
    vec2 n = floor(p);
    vec2 f = fract(p);
    float d1 = 8.0;
    for (int j = -1; j <= 1; j++) {
        for (int i = -1; i <= 1; i++) {
            vec2 g = vec2(float(i), float(j));
            vec2 o = waterHash22(n + g);
            o = 0.5 + 0.44 * sin(tShift + 6.2831853 * o);
            vec2 r = g + o - f;
            d1 = min(d1, dot(r, r));
        }
    }
    return pow(clamp(sqrt(d1) * 1.38, 0.0, 1.0), 3.4);
}

float waterDualVoronoiCaustics(vec2 xz, float scale, float t) {
    vec2 p1 = xz * (1.9 * max(scale, 0.25)) + vec2(t * 0.24, -t * 0.18);
    float c1 = waterVoronoiCausticOctave(p1, t * 1.75);
    if (uQualityTier <= 0) return c1;
    vec2 p2 = vec2(xz.x * 0.82 - xz.y * 0.57, xz.x * 0.57 + xz.y * 0.82) * (3.25 * max(scale, 0.25)) - vec2(t * 0.31, t * 0.21);
    float c2 = waterVoronoiCausticOctave(p2, -t * 1.45);
    return clamp(c1 * 0.68 + c2 * 0.52, 0.0, 1.65);
}

void main() {
    vec4 simC = sampleWaterBilinear(vTexCoord);
    float eta = simC.r;
    float foam = simC.a;

    vec3 geomN = normalize(vBaseNormal);
    vec3 N = geomN;
    float waveSlopeMag = 0.0;
    if (vIsTopSurface > 0.5) {
        float eps = 1.0 / float(uGridSize);
        float eL = sampleWaterBilinear(vTexCoord - vec2(eps, 0.0)).r;
        float eR = sampleWaterBilinear(vTexCoord + vec2(eps, 0.0)).r;
        float eD = sampleWaterBilinear(vTexCoord - vec2(0.0, eps)).r;
        float eU = sampleWaterBilinear(vTexCoord + vec2(0.0, eps)).r;

        float dx = max(uWaterScale.x * (2.0 * eps), 0.01);
        float dz = max(uWaterScale.z * (2.0 * eps), 0.01);
        float dHx = ((eR - eL) * uWaveHeight) / dx;
        float dHz = ((eU - eD) * uWaveHeight) / dz;
        waveSlopeMag = length(vec2(dHx, dHz));

        // Organic multi-directional sub-texel capillary ripples + subtle wake chop shimmer
        vec2 wp = vWorldPos.xz;
        float pA = dot(wp, vec2(4.3, 2.6)) + uTime * 1.65;
        float pB = dot(wp, vec2(-3.1, 5.1)) - uTime * 1.45;
        float pC = dot(wp, vec2(7.4, -5.8)) + uTime * 2.25;
        float pD = dot(wp, vec2(-6.7, -4.4)) - uTime * 2.65;
        float ampCap = 0.010 + clamp(foam * 0.014 + waveSlopeMag * 0.008, 0.0, 0.018);
        float microX = (cos(pA) * 0.36 - cos(pB) * 0.30 + cos(pC) * 0.20 - cos(pD) * 0.14) * ampCap;
        float microZ = (cos(pA) * 0.24 + cos(pB) * 0.40 - cos(pC) * 0.20 + cos(pD) * 0.16) * ampCap;

        vec3 localN = normalize(vec3(-(dHx + microX), 1.0, -(dHz + microZ)));
        N = normalize(mat3(transpose(inverse(uModel))) * localN);
    }

    vec3 V = normalize(uCameraPos - vWorldPos);
    if (dot(N, V) < 0.0) N = -N;
    vec3 sunDir = normalize(uSunDir);

    // Schlick Fresnel for Water IOR 1.333 (F0 = 0.02)
    float NdotV = clamp(dot(N, V), 0.015, 1.0);
    float fresnel = 0.02 + 0.98 * pow(1.0 - NdotV, 5.0);

    // Effective PBR roughness, aerated turquoise wake trail & organic breaking whitecap foam
    float crestWhitecap = smoothstep(0.32, 0.78, max(eta, 0.0))
                        * smoothstep(0.55, 1.38, waveSlopeMag)
                        * 0.68 * vIsTopSurface;
    float whiteFoamRaw = clamp(smoothstep(0.05, 0.68, foam) + crestWhitecap, 0.0, 1.0);
    float wakeAeration = clamp(
        smoothstep(0.02, 0.38, foam) * 0.88
        + smoothstep(0.30, 0.88, waveSlopeMag) * 0.36 * vIsTopSurface,
        0.0,
        0.86
    );
    float roughness = clamp(uWaterRoughness + waveSlopeMag * 0.04 + wakeAeration * 0.16 + whiteFoamRaw * 0.40, 0.012, 0.90);

    vec3 baseWater = pow(uBaseColor, vec3(2.2));
    vec3 shallowCol = mix(baseWater, vec3(0.12, 0.54, 0.64), 0.35);
    vec3 deepCol = baseWater * vec3(0.14, 0.34, 0.48);
    float verticalT = clamp(0.5 - vLocalPos.y, 0.0, 1.0);
    vec3 scatterCol = mix(shallowCol, deepCol, verticalT * (1.0 - uWaterClarity * 0.4));

    // L1 SH GI diffuse scatter + Subsurface crest & wake turquoise aeration
    float NdotL = max(dot(N, sunDir), 0.0);
    vec3 shIrr = evalShIrradiance(N);
    vec3 skyDiffuse = mix(uHemiSky * uHemiIntensity * 0.35, shIrr * 0.55 + uHemiSky * 0.18, 0.65);
    float crestScatter = clamp(eta * 2.2, 0.0, 1.0) * pow(max(dot(V, -sunDir) * 0.5 + 0.5, 0.0), 2.2);
    vec3 aeratedTurquoise = vec3(0.06, 0.44, 0.52) * (skyDiffuse * 0.90 + uSunColor * uSunIntensity * 0.24);
    vec3 waterVolumeLit = scatterCol * (skyDiffuse + uSunColor * uSunIntensity * 0.20 * (0.35 + 0.65 * NdotL))
                        + vec3(0.05, 0.34, 0.40) * crestScatter * uSunIntensity * 0.36
                        + aeratedTurquoise * (wakeAeration * 0.34);

    // PBR Environment IBL Reflection (richer dark trough contrast + bright sky horizon)
    vec3 R = reflect(-V, N);
    vec3 envRefl;
    if (uHasEnvCubemap == 1) {
        envRefl = pow(textureLod(uEnvCubemap, R, roughness * 4.5).rgb, vec3(2.2)) * 2.15;
    } else {
        envRefl = mix(uHemiGround * 0.62, uHemiSky, clamp(R.y * 0.5 + 0.5, 0.0, 1.0)) * uHemiIntensity;
    }

    // Direct PBR GGX Specular (Sun + up to 4 local point/spot lights)
    vec3 directSpec = evalWaterPbrSpecular(N, V, sunDir, roughness, uSunColor * uSunIntensity * 0.85);
    for (int i = 0; i < MAX_WATER_LOCAL_LIGHTS; i++) {
        if (i >= uLocalLightCount) break;
        vec3 toLight = uLocalLightPos[i] - vWorldPos;
        float dist = length(toLight);
        float maxDist = max(uLocalLightDistance[i], 0.1);
        if (dist < maxDist) {
            vec3 L = toLight / max(dist, 0.0001);
            float att = clamp(1.0 - pow(dist / maxDist, 2.0), 0.0, 1.0);
            att = (att * att) / max(1.0 + dist * dist * 0.25, 1.0);
            if (uLocalLightType[i] == 1) {
                float spotCos = dot(-L, normalize(uLocalLightDir[i]));
                att *= smoothstep(uLocalLightCosAngle[i], uLocalLightCosAngle[i] + 0.12, spotCos);
            }
            directSpec += evalWaterPbrSpecular(N, V, L, roughness, uLocalLightColor[i] * (uLocalLightIntensity[i] * 0.22) * att);
        }
    }

    // Screen-Space Refraction using rendered opaque scene texture + depth buffer
    vec3 transmittedBody = waterVolumeLit;
    if (uHasRefraction == 1) {
        vec2 screenUv = clamp(gl_FragCoord.xy / max(uViewportSize, vec2(1.0)), vec2(0.002), vec2(0.998));
        vec3 viewNormalDelta = (uView * vec4(N - geomN, 0.0)).xyz;
        float camDist = length(uCameraPos - vWorldPos);
        float refractStrength = mix(0.032, 0.068, uWaterClarity) * clamp(4.5 / max(camDist, 1.2), 0.25, 1.15);
        vec2 offsetUv = viewNormalDelta.xy * refractStrength;
        if (vIsTopSurface < 0.5) {
            // Subtle glass-wall prism bend on vertical side faces
            offsetUv += (uView * vec4(N, 0.0)).xy * 0.018;
        }
        vec2 refrUv = clamp(screenUv + offsetUv, vec2(0.003), vec2(0.997));

        float waterLinZ = linearizeDepth(gl_FragCoord.z);
        float refrDepth = texture(uRefractionDepthTex, refrUv).r;
        float refrLinZ = linearizeDepth(refrDepth);

        // Depth guard: avoid refracting objects that stand ABOVE / in front of the water surface
        if (refrLinZ < waterLinZ + 0.01) {
            refrUv = screenUv;
            refrDepth = texture(uRefractionDepthTex, screenUv).r;
            refrLinZ = linearizeDepth(refrDepth);
        }

        float submergedDepth = clamp(max(refrLinZ - waterLinZ, 0.0), 0.0, 14.0);
        // Beer-Lambert wavelength-selective absorption (red attenuates fastest, cyan-blue penetrates deepest)
        vec3 absorptionSigma = mix(vec3(2.1, 0.95, 0.72), vec3(0.55, 0.16, 0.10), uWaterClarity) * (vec3(1.2) - baseWater * 0.55);
        vec3 transmittance = exp(-absorptionSigma * (submergedDepth + 0.08));

        vec3 refrScene = texture(uRefractionTex, refrUv).rgb;
        // Crisp dual-octave Voronoi caustics dancing across submerged floor and refracted water depth
        vec2 caustUv = vWorldPos.xz + sunDir.xz * (submergedDepth * 0.42);
        float causticWeb = waterDualVoronoiCaustics(caustUv, uCausticScale, uTime);
        float causticGlow = causticWeb * exp(-submergedDepth * 0.34) * uWaterClarity * clamp(uCausticIntensity, 0.0, 2.5);
        refrScene += uSunColor * max(uSunIntensity, 0.30) * causticGlow * 0.36 * (0.28 + 0.72 * NdotL);

        transmittedBody = refrScene * transmittance + waterVolumeLit * (1.0 - transmittance);
    }

    // Wake aeration shifts disturbed water trail toward vivid translucent turquoise-aqua before whitecaps form
    transmittedBody = mix(transmittedBody, aeratedTurquoise * 1.15, wakeAeration * 0.56);

    if (vIsTopSurface < 0.5) {
        float meniscus = smoothstep(0.34, 0.5, vLocalPos.y);
        transmittedBody += vec3(0.08, 0.24, 0.30) * meniscus * 0.30;
    }

    // Energy-conserving Fresnel blend between underwater refraction and sky/cubemap reflection + GGX highlights
    float reflWeight = clamp(fresnel * (1.0 - whiteFoamRaw * 0.62), 0.02, 0.96);
    vec3 color = mix(transmittedBody, envRefl, reflWeight) + directSpec * (1.0 - whiteFoamRaw * 0.48);

    // Feathered flow-sheared domain-warped FBM & micro-bubble frothy seafoam advected by SWE wake flow
    vec2 flowVel = simC.gb;
    float flowMag = length(flowVel);
    vec2 flowDir = (flowMag > 0.005) ? (flowVel / flowMag) : vec2(1.0, 0.0);
    vec2 flowPerp = vec2(-flowDir.y, flowDir.x);
    vec2 shearedPos = vec2(
        dot(vWorldPos.xz, flowDir) * mix(1.0, 0.56, clamp(flowMag * 1.8, 0.0, 1.0)),
        dot(vWorldPos.xz, flowPerp) * mix(1.0, 1.32, clamp(flowMag * 1.8, 0.0, 1.0))
    );
    vec2 fUv = shearedPos * 3.1 - flowVel * 0.28 + vec2(uTime * 0.04, -uTime * 0.03);
    vec2 warp = vec2(waterFoamFbm(fUv * 0.85), waterFoamFbm(fUv * 0.85 + vec2(5.2, 1.3))) * 0.82;
    float macroLace = waterFoamFbm(fUv + warp);
    float ridgeWeb = 1.0 - abs(waterValueNoise(fUv * 3.9 + warp * 1.25) * 2.0 - 1.0);
    float fineBubbles = waterValueNoise(fUv * 10.2 - warp * 0.85 + vec2(uTime * 0.12));
    float organicCell = clamp(macroLace * 0.48 + ridgeWeb * 0.34 + fineBubbles * 0.18, 0.0, 1.0);

    float covMin = mix(0.62, 0.10, whiteFoamRaw);
    float covMax = mix(0.92, 0.60, whiteFoamRaw);
    float lacyMask = smoothstep(covMin, covMax, organicCell);
    float foamOpacity = smoothstep(0.03, 0.70, whiteFoamRaw) * mix(0.36, 0.96, lacyMask);
    float foamPattern = clamp(foamOpacity, 0.0, 0.95);

    // Subsurface turquoise foam fringe transitioning into crisp sunlit frothy white foam
    float foamRelief = clamp((organicCell - 0.30) * 1.70, 0.0, 1.0);
    vec3 foamLit = uSunColor * uSunIntensity * (0.28 + 0.58 * NdotL + 0.14 * foamRelief) + skyDiffuse * 0.92 + vec3(0.09);
    vec3 foamColor = mix(vec3(0.30, 0.75, 0.84), vec3(0.97, 0.99, 1.0), smoothstep(0.10, 0.72, lacyMask * (0.62 + 0.38 * foamRelief))) * foamLit;
    color = mix(color, foamColor, foamPattern * 0.80);

    if (uSelected > 0.5) {
        color += vec3(0.10, 0.22, 0.12);
    }

    // Atmospheric distance fog
    vec3 viewRay = normalize(vWorldPos - uCameraPos);
    float camDist = length(uCameraPos - vWorldPos);
    float fogFactor = clamp((camDist - uFogNear) / max(uFogFar - uFogNear, 1.0), 0.0, 1.0);
    float mu = clamp(dot(viewRay, sunDir), -1.0, 1.0);
    float mieAureole = pow(max(mu, 0.0001), 6.0) * 0.28 * max(uMieScale, 0.0);
    vec3 aerialSky = mix(uSkyHorizon, uSkyTop, clamp(viewRay.y * 0.5 + 0.5, 0.0, 1.0)) * (0.65 + 0.35 * max(uRayleighScale, 0.1));
    vec3 fogLinear = mix(pow(uFogColor, vec3(2.2)), aerialSky + uSunColor * mieAureole, 0.48);
    color = mix(color, fogLinear, fogFactor);

    float alpha = 1.0;
    if (uHasRefraction == 0) {
        float baseAlpha = mix(0.86, 0.36, clamp(uWaterClarity, 0.0, 1.0));
        float sideBoost = (vIsTopSurface < 0.5) ? 0.10 : 0.0;
        alpha = clamp(baseAlpha + fresnel * 0.34 + foamPattern * 0.38 + wakeAeration * 0.12 + sideBoost, 0.28, 0.95);
    }

    if (uOutputLinearHdr == 1) {
        fragColor = vec4(max(color, vec3(0.0)), alpha);
        return;
    }
    vec3 mapped = acesFilmic(color * uExposure);
    vec3 srgb = pow(mapped, vec3(1.0 / 2.2));
    fragColor = vec4(srgb, alpha);
}
"""

    const val FOAM_VERTEX = """#version 300 es
precision highp float;
precision highp int;

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aInstPosRadius;   // uSim, vSim, lifeT, radiusMeters
layout(location = 3) in vec4 aInstVelStretch;  // seed, speedNorm, 0, 0
layout(location = 4) in vec3 aInstScale;       // randomized 3D cluster scale xyz
layout(location = 5) in vec2 aInstParams;      // alpha, aerationMix

uniform mat4 uModel;
uniform mat4 uViewProj;
uniform sampler2D uWaterSimTex;
uniform int uGridSize;
uniform int uIsFloatSim;
uniform float uWaveHeight;
uniform float uWaterScaleY;
uniform vec3 uWaterScale;

out vec3 vWorldPos;
out vec3 vWorldNormal;
out float vAlpha;
out float vSpeedNorm;
out float vAeration;
out float vSeed;

float decodeEta(vec4 raw) {
    return (uIsFloatSim == 1) ? raw.r : (raw.r - 0.5) * 3.0;
}

float sampleEtaBilinear(vec2 uv) {
    vec2 f = clamp(uv, vec2(0.0), vec2(1.0)) * float(uGridSize - 1);
    ivec2 i0 = ivec2(floor(f));
    ivec2 i1 = min(i0 + ivec2(1), ivec2(uGridSize - 1));
    vec2 t = f - vec2(i0);
    float e00 = decodeEta(texelFetch(uWaterSimTex, i0, 0));
    float e10 = decodeEta(texelFetch(uWaterSimTex, ivec2(i1.x, i0.y), 0));
    float e01 = decodeEta(texelFetch(uWaterSimTex, ivec2(i0.x, i1.y), 0));
    float e11 = decodeEta(texelFetch(uWaterSimTex, i1, 0));
    return mix(mix(e00, e10, t.x), mix(e01, e11, t.x), t.y);
}

void main() {
    vec2 uv = aInstPosRadius.xy;
    float eta = sampleEtaBilinear(uv);
    float eps = 1.0 / float(uGridSize);
    float eL = sampleEtaBilinear(uv - vec2(eps, 0.0));
    float eR = sampleEtaBilinear(uv + vec2(eps, 0.0));
    float eD = sampleEtaBilinear(uv - vec2(0.0, eps));
    float eU = sampleEtaBilinear(uv + vec2(0.0, eps));
    float dx = max(uWaterScale.x * (2.0 * eps), 0.01);
    float dz = max(uWaterScale.z * (2.0 * eps), 0.01);
    float dHx = ((eR - eL) * uWaveHeight) / dx;
    float dHz = ((eU - eD) * uWaveHeight) / dz;
    vec3 localWaveN = normalize(vec3(-dHx, 1.0, -dHz));
    vec3 waveN = normalize(mat3(transpose(inverse(uModel))) * localWaveN);

    float localDisp = clamp((eta * uWaveHeight) / max(uWaterScaleY, 0.12), -0.55, 1.15);
    vec3 localCenter = vec3(uv.x - 0.5, 0.5 + localDisp, uv.y - 0.5);
    vec3 worldCenter = (uModel * vec4(localCenter, 1.0)).xyz + waveN * 0.004;

    float seed = aInstVelStretch.x;
    float speedNorm = clamp(aInstVelStretch.y, 0.0, 1.0);
    vec2 dirUv = aInstVelStretch.zw;
    float dirLen = length(dirUv);
    float radius = abs(aInstPosRadius.w) * mix(0.62, 1.18, smoothstep(0.0, 1.0, speedNorm));

    // Align 3D foam cluster along wake flow tangent so ridges flow continuously along the V-wake
    float rotAng = (dirLen > 0.01) ? atan(dirUv.y, dirUv.x) : seed;
    float cy = cos(rotAng);
    float sy = sin(rotAng);
    vec3 rotPos = vec3(aPosition.x * cy - aPosition.z * sy, aPosition.y, aPosition.x * sy + aPosition.z * cy);
    vec3 rotNorm = vec3(aNormal.x * cy - aNormal.z * sy, aNormal.y, aNormal.x * sy + aNormal.z * cy);
    float lobe = 0.82 + 0.20 * sin(aPosition.x * 4.2 + seed) * cos(aPosition.z * 4.2 - seed * 1.1)
               + 0.10 * sin(aPosition.y * 4.8 + seed * 0.7);
    vec3 sculpted = rotPos * (aInstScale * lobe) * radius;

    vec3 refX = (abs(waveN.x) > 0.94) ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    vec3 tZ = normalize(cross(refX, waveN));
    vec3 tX = cross(waveN, tZ);
    vec3 wp = worldCenter + tX * sculpted.x + waveN * sculpted.y + tZ * sculpted.z;

    vec3 invScale = vec3(1.0) / max(aInstScale, vec3(0.18));
    vec3 localN = normalize(rotNorm * invScale);
    vec3 wn = normalize(tX * localN.x + waveN * localN.y + tZ * localN.z);

    vWorldPos = wp;
    vWorldNormal = wn;
    vAlpha = aInstParams.x;
    vSpeedNorm = speedNorm;
    vAeration = aInstParams.y;
    vSeed = seed;
    gl_Position = uViewProj * vec4(wp, 1.0);
}
"""

    const val FOAM_FRAGMENT = """#version 300 es
precision highp float;
precision highp int;

uniform vec3 uCameraPos;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform float uSunIntensity;
uniform vec3 uHemiSky;
uniform vec3 uHemiGround;
uniform float uHemiIntensity;
uniform vec3 uFogColor;
uniform float uFogNear;
uniform float uFogFar;
uniform float uExposure;
uniform int uOutputLinearHdr;

in vec3 vWorldPos;
in vec3 vWorldNormal;
in float vAlpha;
in float vSpeedNorm;
in float vAeration;
in float vSeed;

out vec4 fragColor;

vec3 acesFilmic(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

float foamHash21(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float foamValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(foamHash21(i), foamHash21(i + vec2(1.0, 0.0)), u.x),
        mix(foamHash21(i + vec2(0.0, 1.0)), foamHash21(i + vec2(1.0, 1.0)), u.x),
        u.y
    );
}

void main() {
    vec3 N = normalize(vWorldNormal);
    vec3 V = normalize(uCameraPos - vWorldPos);
    if (dot(N, V) < 0.0) N = -N;
    vec3 sunDir = normalize(uSunDir);

    float NdotV = clamp(dot(N, V), 0.02, 1.0);
    float NdotL = max(dot(N, sunDir), 0.0);
    float topMask = clamp(N.y * 0.5 + 0.5, 0.0, 1.0);

    // Soft volumetric 3D edge dissolution removes polygon silhouettes while preserving 3D depth & self-shading
    float edgeSoft = pow(NdotV, 1.55);

    // Multi-scale porous frothy seafoam + translucent aqua-turquoise subsurface glow + micro-bubble sparkle
    float spd = clamp(vSpeedNorm, 0.0, 1.0);
    vec2 cellP = vWorldPos.xz * 12.5 + vec2(vSeed * 1.7, -vSeed * 1.1);
    float pores = foamValueNoise(cellP) * 0.50 + foamValueNoise(cellP * 2.7) * 0.32 + foamValueNoise(cellP * 6.2) * 0.18;
    float crestWhite = clamp(topMask * 0.66 + NdotL * 0.24 + (pores - 0.34) * 0.54 - vAeration * 0.30, 0.0, 1.0);

    vec3 H = normalize(V + sunDir);
    float sparkle = pow(max(dot(N, H), 0.0), 36.0) * pores * 0.22 * NdotL;
    vec3 envAmbient = mix(uHemiGround * 0.45, uHemiSky, topMask) * uHemiIntensity;
    vec3 subSurfAqua = vec3(0.14, 0.56, 0.66) * (1.0 - topMask) * 0.28 * uHemiIntensity;
    vec3 lightTerm = envAmbient * 0.76 + uSunColor * uSunIntensity * (0.28 + 0.62 * NdotL) + vec3(0.11);
    vec3 baseTint = mix(vec3(0.30, 0.77, 0.87), vec3(0.97, 0.99, 1.0), smoothstep(0.16, 0.72, crestWhite));
    vec3 lit = baseTint * lightTerm + subSurfAqua + uSunColor * uSunIntensity * sparkle;

    float camDist = length(uCameraPos - vWorldPos);
    float fogFactor = clamp((camDist - uFogNear) / max(uFogFar - uFogNear, 1.0), 0.0, 1.0);
    lit = mix(lit, pow(uFogColor, vec3(2.2)), fogFactor * 0.65);

    float speedOpacity = smoothstep(0.03, 0.52, spd);
    float poreAlpha = smoothstep(mix(0.46, 0.16, spd), 0.78, pores * 0.62 + NdotV * 0.46);
    float alpha = clamp(vAlpha * speedOpacity * edgeSoft * poreAlpha, 0.0, 0.78);
    if (alpha < 0.02) discard;

    if (uOutputLinearHdr == 1) {
        fragColor = vec4(max(lit, vec3(0.0)), alpha);
        return;
    }
    vec3 mapped = acesFilmic(lit * uExposure);
    vec3 srgb = pow(mapped, vec3(1.0 / 2.2));
    fragColor = vec4(srgb, alpha);
}
"""

    const val SPLASH_VERTEX = """#version 300 es
precision highp float;
precision highp int;

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aInstPosRadius;   // worldPos.xyz, radiusMeters
layout(location = 3) in vec4 aInstVelStretch;  // vel.xyz, stretchFactor
layout(location = 4) in vec3 aInstScale;       // randomized 3D scale xyz
layout(location = 5) in vec2 aInstParams;      // alpha, foamMix

uniform mat4 uViewProj;

out vec3 vWorldPos;
out vec3 vWorldNormal;
out vec2 vParams;
out float vSeed;

void main() {
    vec3 vel = aInstVelStretch.xyz;
    float speed = length(vel);
    vec3 dir = (speed > 0.05) ? (vel / speed) : vec3(0.0, 1.0, 0.0);
    vec3 upRef = (abs(dir.y) < 0.92) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 t1 = normalize(cross(upRef, dir));
    vec3 t2 = cross(dir, t1);

    float seed = dot(aInstScale, vec3(12.9898, 78.233, 37.719));
    float foamMix = clamp(aInstParams.y, 0.0, 1.0);

    // Sculpt low-poly 3D icosphere: clear droplets stay sleek teardrops; aerated plumes billow organically
    float plumeLobe = 1.0 + foamMix * (
        0.22 * sin(aPosition.x * 5.2 + seed) * cos(aPosition.z * 4.8 - seed)
        + 0.14 * sin(aPosition.y * 5.6 + seed * 1.3)
    );
    vec3 randScaled = aPosition * (aInstScale * plumeLobe);
    float stretch = clamp(aInstVelStretch.w, 0.0, 1.35);
    float radialScale = (1.0 - 0.14 * stretch) * clamp(1.0 + 0.20 * stretch * aPosition.y, 0.58, 1.24);
    float axialScale = 1.0 + stretch;

    vec3 localPos = vec3(randScaled.x * radialScale, randScaled.y * axialScale, randScaled.z * radialScale);
    vec3 worldOffset = (t1 * localPos.x + dir * localPos.y + t2 * localPos.z) * aInstPosRadius.w;
    vec3 wp = aInstPosRadius.xyz + worldOffset;

    vec3 invScale = vec3(
        1.0 / max(aInstScale.x * radialScale, 0.20),
        1.0 / max(aInstScale.y * axialScale, 0.20),
        1.0 / max(aInstScale.z * radialScale, 0.20)
    );
    vec3 localN = normalize(aNormal * invScale);
    vec3 wn = normalize(t1 * localN.x + dir * localN.y + t2 * localN.z);

    vWorldPos = wp;
    vWorldNormal = wn;
    vParams = aInstParams;
    vSeed = seed;
    gl_Position = uViewProj * vec4(wp, 1.0);
}
"""

    const val SPLASH_FRAGMENT = """#version 300 es
precision highp float;
precision highp int;

uniform vec3 uCameraPos;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform float uSunIntensity;
uniform vec3 uHemiSky;
uniform vec3 uHemiGround;
uniform float uHemiIntensity;
uniform vec3 uFogColor;
uniform float uFogNear;
uniform float uFogFar;
uniform float uExposure;
uniform int uOutputLinearHdr;

in vec3 vWorldPos;
in vec3 vWorldNormal;
in vec2 vParams;
in float vSeed;

out vec4 fragColor;

vec3 acesFilmic(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

float splashHash21(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float splashValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(splashHash21(i), splashHash21(i + vec2(1.0, 0.0)), u.x),
        mix(splashHash21(i + vec2(0.0, 1.0)), splashHash21(i + vec2(1.0, 1.0)), u.x),
        u.y
    );
}

void main() {
    vec3 N = normalize(vWorldNormal);
    vec3 V = normalize(uCameraPos - vWorldPos);
    if (dot(N, V) < 0.0) N = -N;
    vec3 sunDir = normalize(uSunDir);

    float NdotV = clamp(dot(N, V), 0.02, 1.0);
    float NdotL = max(dot(N, sunDir), 0.0);
    float fresnel = 0.02 + 0.98 * pow(1.0 - NdotV, 4.2);

    // 3D hemisphere reflection + translucent droplet forward scattering
    vec3 R = reflect(-V, N);
    vec3 skyEnv = mix(uHemiGround * 0.45, uHemiSky, clamp(R.y * 0.5 + 0.5, 0.0, 1.0)) * uHemiIntensity;
    float backScatter = pow(clamp(dot(V, -sunDir) * 0.5 + 0.5, 0.0, 1.0), 3.0) * (1.0 - NdotV * 0.35);

    // Differentiate: 0..0.28 = clear glossy droplet | 0.28..0.76 = airy delicate mist/spray fan | >0.76 = underwater milky bubble
    float foamMix = clamp(vParams.y, 0.0, 1.0);
    float mistT = smoothstep(0.26, 0.65, foamMix) * (1.0 - smoothstep(0.74, 0.82, foamMix));
    float bubbleT = smoothstep(0.75, 0.83, foamMix);
    float rough = mix(0.045, 0.40, mistT) * (1.0 - bubbleT * 0.45) + bubbleT * 0.09;
    vec3 H = normalize(V + sunDir);
    float NdotH = max(dot(N, H), 0.0);
    float a = rough * rough;
    float a2 = a * a;
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D = a2 / max(3.14159265 * denom * denom, 0.0001);
    float spec = clamp(D * fresnel * 0.52 * NdotL, 0.0, 4.8);

    // Clear 3D water drop (translucent aqua core + bright Fresnel rim + crisp sun glint)
    vec3 clearCore = vec3(0.10, 0.48, 0.64) * (skyEnv * 0.52 + uSunColor * uSunIntensity * (0.18 + 0.58 * backScatter));
    vec3 clearRim = skyEnv * 1.22 + uSunColor * uSunIntensity * (0.45 * NdotL + 0.42 * backScatter);
    vec3 clearWaterCol = mix(clearCore, clearRim, clamp(fresnel * 1.18, 0.0, 1.0))
                       + uSunColor * uSunIntensity * spec;

    // Delicate misty spray fans (feathery porous noise, airy backlit scatter)
    vec2 spCoord = vWorldPos.xz * 14.5 + vec2(vWorldPos.y * 9.5 + vSeed, -vSeed * 1.3);
    float sprayNoise = splashValueNoise(spCoord) * 0.58 + splashValueNoise(spCoord * 2.9) * 0.42;
    float sprayBright = clamp(0.32 + 0.50 * NdotL + 0.24 * fresnel + (sprayNoise - 0.45) * 0.45, 0.0, 1.0);
    vec3 sprayBase = mix(vec3(0.56, 0.86, 0.94), vec3(0.98, 0.99, 1.0), sprayBright);
    vec3 sprayCol = sprayBase * (uHemiSky * uHemiIntensity * 0.48 + uSunColor * uSunIntensity * (0.30 + 0.42 * NdotL + 0.28 * backScatter) + vec3(0.14))
                  + uSunColor * uSunIntensity * (spec * 0.24);

    // Submerged milky-turquoise bubble spheres (buoyant rim + aqua interior)
    vec3 bubbleInner = vec3(0.26, 0.78, 0.88) * (skyEnv * 0.65 + uSunColor * uSunIntensity * 0.32 + vec3(0.08));
    vec3 bubbleRim = vec3(0.88, 0.98, 1.0) * (skyEnv * 0.75 + uSunColor * uSunIntensity * (0.35 + 0.45 * NdotL) + vec3(0.16));
    vec3 bubbleCol = mix(bubbleInner, bubbleRim, clamp(fresnel * 1.35 + (sprayNoise - 0.4) * 0.25, 0.0, 1.0))
                   + uSunColor * uSunIntensity * (spec * 0.40);

    vec3 lit = mix(clearWaterCol, sprayCol, mistT);
    lit = mix(lit, bubbleCol, bubbleT);

    float camDist = length(uCameraPos - vWorldPos);
    float fogFactor = clamp((camDist - uFogNear) / max(uFogFar - uFogNear, 1.0), 0.0, 1.0);
    lit = mix(lit, pow(uFogColor, vec3(2.2)), fogFactor * 0.65);

    float clearAlpha = clamp(mix(0.32, 0.90, fresnel) + clamp(spec * 0.35, 0.0, 0.45), 0.28, 0.94);
    float mistEdge = pow(NdotV, 1.45) * smoothstep(0.24, 0.78, sprayNoise * 0.64 + NdotV * 0.42);
    float mistAlpha = clamp(mistEdge * 0.56, 0.0, 0.52);
    float bubbleAlpha = clamp(mix(0.38, 0.88, fresnel) * pow(NdotV, 0.65), 0.22, 0.84);
    float combinedAlpha = mix(clearAlpha, mistAlpha, mistT);
    combinedAlpha = mix(combinedAlpha, bubbleAlpha, bubbleT);
    float alpha = clamp(combinedAlpha * vParams.x, 0.0, 0.94);
    if (alpha < 0.02) discard;

    if (uOutputLinearHdr == 1) {
        fragColor = vec4(max(lit, vec3(0.0)), alpha);
        return;
    }
    vec3 mapped = acesFilmic(lit * uExposure);
    vec3 srgb = pow(mapped, vec3(1.0 / 2.2));
    fragColor = vec4(srgb, alpha);
}
"""
}
