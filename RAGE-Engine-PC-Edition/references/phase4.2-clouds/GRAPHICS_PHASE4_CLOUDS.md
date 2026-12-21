# RAGE Graphics — Phase 4: Real-Weather Volumetric Clouds

## Objective

Rebuild the cloud field around a higher-resolution, tileable 3D noise volume and a more detailed weather/voxel representation. The target is natural, immersive cloud morphology and lighting in the existing Android OpenGL ES 3.0 renderer, including camera movement through the cloud layer.

## Reference asset study

The supplied `nubis_noise_generator.hda` is a Houdini Digital Asset, not an Android texture or runtime shader. Its embedded help identifies a tileable 3D texture workflow, an RGBA channel layout, a Perlin-Worley sampler, and a multi-octave Worley sampler. The HDA requests a default 128×128×128 volume and outputs image slices that must be assembled into a 3D texture by the target engine. Its README also requires Houdini to install and run it.

RAGE therefore uses the HDA as a technical reference for the noise model and tiling requirements. The generated runtime volumes are standalone RGBA8 data and have no Houdini dependency.

## Runtime texture layout

### `cloudNoiseBase.bin` — 128³ RGBA8

| Channel | Content |
|---|---|
| R | Four-octave periodic gradient Perlin field (4, 8, 16, 32 lattice frequencies) |
| G | Periodic 3D Worley F1 field, 4 cells per axis |
| B | Periodic 3D Worley F1 field, 8 cells per axis |
| A | Periodic 3D Worley F1 field, 16 cells per axis |

### `cloudNoiseDetail.bin` — 64³ RGBA8

| Channel | Content |
|---|---|
| R | Worley detail, 8 cells per axis |
| G | Worley detail, 16 cells per axis |
| B | Worley detail, 32 cells per axis |
| A | Additional tileable Worley layer, 24 cells per axis |

Both volumes wrap in all three axes and use linear filtering plus mipmaps when uploaded. The base field gives the shader a larger, cleaner range of cloud silhouettes; the detail field creates small cauliflower lobes, broken edges, and wind-sheared wisps.

Regenerate the volumes with:

```bash
python tools/generate_cloud_noise.py --output app/src/main/assets
```

The generator requires Python, NumPy, and Numba. It produces the same byte layout consumed by `GlTextureUtils.loadVolume3DFromAsset`.

## Weather and macro-volume changes

- The weather map remains a tileable 128×128 RGBA field but now uses separate pressure-front, wind-street, mesoscale, cellular, precipitation, and cloud-top signals.
- The macro voxel grid increases from 32×8×32 to 64×16×64. This improves cloud-column continuity and reduces coarse empty-space decisions.
- Macro density is sampled from a conservative 3×3 weather neighborhood. The SDF uses a safety radius and only skips cells that are several macro voxels away from cloud density.
- Weather-map and voxel-grid cache signatures are separated. Changing density no longer forces a full weather-map rebuild; a recreated GL context can re-upload the cached weather field.
- Cloud morphology profiles retain stratus, cirrus, cumulus, and cumulonimbus forms, including cumulonimbus towers and anvil structure.

## Shader and render quality changes

- The domain warp now combines two correlated 3D flow scales, which makes large cloud banks drift while their smaller turbulent structures continue to evolve.
- The Perlin-Worley shape combines a broad low-frequency billow with the higher-frequency cellular Worley channels.
- Convective cloud crowns gain a moisture- and altitude-dependent buoyancy bias rather than relying only on generic sphere-like billows.
- High-detail edge breakup now mixes an additional cellular detail signal into wind-stretched wisps.
- The ray-march budgets are tuned to 20 / 28 / 36 / 46 / 58 samples across PERFORMANCE / BALANCED / HIGH / ULTRA / EXTREME profiles. Sun-light sampling is tuned to 1 / 2 / 2 / 3 / 4.
- Cloud render resolution increases progressively to 0.35 / 0.50 / 0.58 / 0.68 / 0.82 of the viewport dimensions. Checkerboard reconstruction and temporal history remain in place.

## Performance and compatibility notes

- The two 3D noise assets now occupy 9 MiB uncompressed (8 MiB base + 1 MiB detail), before mipmaps. This increases GPU memory use but avoids generating noise on the mobile CPU at runtime.
- The 64×16×64 voxel field occupies 256 KiB as RGBA8. Weather data remains 64 KiB.
- PERFORMANCE and BALANCED profiles deliberately retain lower ray and screen-resolution budgets for mobile devices.
- No new Android permissions, external runtime libraries, Houdini runtime, or UI settings are required.
- The supplied HDA is not redistributed into the Android application; only the generated open-format texture data and generator script are included.

## Validation status

- Generated volume byte sizes and channel statistics checked; output is 128³ RGBA8 and 64³ RGBA8.
- Project source paths and texture dimensions updated consistently.
- Kotlin source syntax checked separately with lightweight stubs; the weather/voxel map generation and cache-hit paths were exercised on the JVM.
- GLSL source declarations and renderer uniform bindings were checked. A separate off-screen OpenGL ES 3.0 software context subsequently compiled and linked the cloud ray marcher, temporal resolve, and cloud composite programs; this is not a target-device GPU test.
- Full Android Gradle build could not be run in the current environment because the wrapper needs Gradle 9.3.1 from `services.gradle.org` and network DNS is unavailable.
- No Android device/GPU runtime capture was available in this session. Final visual calibration, thermal behavior, and frame-time validation still need to be performed in the actual app.


## Phase 4.1 — build-source integrity

The GitHub Actions workflow previously reconstructed the app from a bundled
base ZIP plus the historical patch queue. That path could ignore newer direct
source files and build an older cloud implementation. The workflow now builds
the checked-out repository itself, validates all three cloud texture payload
sizes before compilation, and records the source commit SHA with the APK. The
missing hard-coded `debug.keystore` dependency was also removed; Android Gradle
Plugin's standard generated debug keystore is used for `assembleDebug`.

The actual Android/GLES device render still requires a successful CI build and
a device capture. This environment has no configured Gradle installation and
no DNS access to download the pinned Gradle distribution, so an APK cannot be
claimed as built here.


## Phase 4.1 — temporal empty-space safety

The ray marcher now verifies live weather coverage before using the static macro
SDF to skip a sample. The cached voxel field is built from the base weather map,
whereas the shader can blend a rotated weather map and evolve coverage through
a convective lifecycle. Treating a low static voxel density as proof of empty
space could therefore cut a newly forming cloud. The skip is now gated by the
same low-coverage condition that makes `cloudDensity` return zero; this keeps
the acceleration conservative during cloud evolution. When global coverage is
above that low-coverage gate, the shader favors correctness and does not use
this early skip.


## Phase 4.1 — verification performed

- `tools/validate_cloud_assets.py` passed: base volume 8,388,608 bytes, detail
  volume 1,048,576 bytes, and blue-noise texture 4,096 bytes.
- `NubisAtmosphereSystem.kt` compiled with lightweight model/GL test stubs. The
  runtime harness passed the weather-map payload size (128×128 RGBA8), voxel
  payload size (64×16×64 RGBA8), unchanged-settings cache path, GL-context-reset
  re-upload path, and non-storm lightning gate. Generation plus first upload
  payload construction measured about 272 ms in the test JVM (not a device
  performance benchmark).
- The actual runtime GLSL strings for the cloud ray marcher, temporal resolve,
  and cloud composite were compiled and linked against the fullscreen vertex
  shader in an OpenGL ES 3.0 ANGLE context. All three programs linked. This is a
  software validation and does not replace tests on the target Android GPU.
- The complete Android Gradle build and on-device frame-time/thermal checks are
  still pending because Gradle 9.3.1 is not installed locally and its distribution
  cannot be downloaded in this network-restricted environment. The corrected
  GitHub Actions pipeline is configured to perform that build from the exact
  checked-out source.


## Phase 4.2 — thermodynamic weather coupling

The cloud field now receives a second tileable 128×128 RGBA8 map. It is derived
from the existing mesoscale weather field so its structures remain spatially
coherent and it does not require a second expensive procedural-noise pass.

| Channel | Meaning | Runtime use |
|---|---|---|
| R | Relative humidity proxy | Condensation potential and cloud moisture |
| G | CAPE-like convective potential | Cumulus/cumulonimbus vertical growth |
| B | Vertical-lift proxy | Thermal updraft pulses and convective crowns |
| A | Static-stability proxy | Limits vertical growth and favours layered decks |

The base climate values vary by CLEAR / PARTLY_CLOUDY / OVERCAST / FOG / STORM
and are adjusted by the selected cloud formation. Per-cell values are then
modulated by the existing weather-map coverage, morphology, precipitation and
top-height channels. The shader uses the thermodynamic field alongside the
weather map to shape the vertical density profile, condensation threshold,
thermal pulse and cauliflower crown strength. The existing cloud ray marcher,
Beer–Lambert extinction, sun-cone sampling, temporal resolve and terrain shadow
path remain in place.

The texture is cached separately from the 3D voxel grid, re-uploaded after EGL
context recreation, and bound to texture unit 5 in the cloud fragment program.
Its 64 KiB payload is negligible relative to the 9 MiB 3D shape/detail volumes.

These quantities are **dimensionless procedural weather proxies**. They make
the cloud behaviour more coherent and physically motivated, but they are not
measured atmospheric profiles and do not constitute a Navier–Stokes / CFD
simulation. True cloud microphysics, phase changes, precipitation shafts and
large-scale weather forecasting remain future work.

## Phase 4.2 — verification performed

- Kotlin weather-system harness compiled and ran against lightweight model / GL
  upload stubs. It verified the two 128×128 RGBA8 maps, the 64×16×64 RGBA8 voxel
  texture, cache hits, settings invalidation, GL-context reset/re-upload, and
  climate relationships (fog humidity above clear, storm convective potential
  and lift above clear, storm less stable than fog).
- The harness also checked that the thermodynamic channels retain headroom and
  do not collapse to constant 1.0 values.
- The exact runtime cloud, temporal and composite shader programs compiled and
  linked in an OpenGL ES 3.0 ANGLE context after the new sampler was added.
- The Android Gradle build and Android-device GPU / thermal / frame-time tests
  remain pending for the same Gradle-distribution network limitation described
  above.

## Phase 4.2 shape calibration note

The 3D Worley channels are stored as `1 − F1` and are consumed in that
orientation by the Perlin–Worley billow function. An experimental inversion was
not retained. Coverage thresholds are formation-specific: cumulus is more
sparse, cumulonimbus is intermediate, and stratus retains broader continuous
coverage. See `GRAPHICS_PHASE4_2_WEATHER_DYNAMICS.md` for the thermodynamic
field, visual-tuning rationale and remaining validation limits.
