# RAGE PC 0.24 — Renderer Revival

Status: renderer baseline audited against `main` commit `24e3a60915f47581c1e437cf5be4532c1afc9fdc` (RAGE PC 0.23.0).

This document is the working source of truth for the next graphics update. It separates features that already exist in the Windows/Vulkan renderer from capabilities that are only present in archived mobile reference code or remain future work.

The visual north star is **photographic, physically grounded open-world rendering**: believable surface response, natural illumination, convincing atmosphere and water, and consistent image quality from close-up materials to wide outdoor scenes. "GTA 10" is an aspirational quality target, not a claim that a small engine update can reproduce the production scale or full rendering stack of a major commercial game.

The supplied *Kit de realismo da RAGE Engine* recommends building one small, exceptionally convincing reference scene first (its example is a swimming pool at sunset), then expanding the technique set one system at a time while measuring frame time. That sequencing is adopted here.

### Adapting the supplied kit to the actual PC engine

The kit describes a Three.js implementation and lists WebGL/WebGPU packages. The current PC project is a native C++20/Vulkan renderer. Three.js modules such as `three-clouds-webgpu`, `three-geospatial`, `three-gpu-pathtracer` and the listed water packages are therefore **not drop-in dependencies** for RAGE PC. Their techniques can be studied and ported into Vulkan, but their JavaScript renderer code cannot simply be linked into this engine.

The kit's transferable priorities are:
- Photographic HDRIs for environment lighting and high-quality PBR texture sets from sources such as Poly Haven and ambientCG, retaining their asset licenses.
- Correct material channels and texture filtering, not only a more dramatic lighting preset.
- Cascaded shadows with PCSS/contact detail, screen-space indirect light and reflections.
- A dedicated water system, followed by more advanced cloud/weather work.
- One change at a time, with FPS and memory checked after each change.

The PC renderer already contains CSM/PCSS, SSR, SSGI, HDRI import/IBL and a procedural volumetric sky. The update should improve and connect those real systems instead of importing a second renderer or duplicating existing features.

## Goals

- Preserve the existing Windows-first C++20 and Vulkan renderer.
- Improve lighting, shadows, reflections and volumetric clouds in independently testable slices.
- Keep a conventional raster/Vulkan fallback. Hardware ray tracing must not become a requirement.
- Measure frame time, GPU memory and visual quality before increasing default quality settings.
- Never mark a visual feature complete from source inspection or successful compilation alone.

## 1. Current renderer: audited baseline

### Frame and material pipeline

The current PC path uses floating-point HDR scene targets, an ACES tone-mapping pass and manual EV exposure. The scene pass draws the fullscreen sky first and then opaque geometry. Opaque output includes HDR radiance, world-space normal/roughness and albedo/metallic data, with sampled scene depth. A min/max Hi-Z depth pyramid feeds the screen-space effects. The effects are composited and reconstructed before the final ACES presentation pass; the editor UI is drawn separately.

The material path is forward Cook-Torrance/GGX PBR with clearcoat support. Image-based lighting uses diffuse irradiance, a GGX-prefiltered environment and a split-sum BRDF integration LUT. Material texture bindings include base color, normal, metallic/roughness, occlusion and emissive maps.

### Lighting

**Already implemented**
- One directional-light data path drives direct PBR lighting.
- Split-sum IBL supplies diffuse and specular environment lighting.
- The physical sky generator evaluates Rayleigh and Mie single scattering, ozone absorption and the solar disc, then produces an HDR environment for the existing IBL path.
- Multi-bounce diffuse-visibility and roughness-aware specular-occlusion approximations are present.

**Implemented in the PC renderer**
- Point and spot lights are supported as scene components, with serialized color, intensity, range, local direction and spot-cone angles.
- A shared per-scene light list feeds up to 16 local lights to each material draw. The initial path uses bounded inverse-square attenuation and a smooth range fade; spot lights add a smooth inner/outer cone.
- PBR and Toon materials receive local direct lighting. Unlit materials intentionally bypass it.
- Parent transforms affect local-light position and spot direction. Invalid or out-of-range component values are sanitized during load and render-list collection.

**Still not implemented**
- Local point/spot shadow maps and contact shadows. Directional CSM remains the only shadow-casting light path.
- Frustum/clustered/tiled light culling or a GPU light-list strategy. This first pass uses a deterministic 16-light scene cap.
- Dynamic GPU atmosphere LUTs, a complete sun/moon cycle and automatic/temporal exposure.

The mobile reference renderer contains local-light examples, but those examples are not proof that the PC Vulkan scene path supports them.

### Shadows

**Already implemented**
- Four cascaded directional shadow maps.
- Practical logarithmic/uniform split blending, overlapping cascade transitions, texel-snapped projections and fitted light-space depth ranges.
- Runtime resolution presets: Low 1024², Medium 2048², High 4096² and Ultra 4096² per cascade.
- Hard, Poisson PCF and optional PCSS filtering, including blocker search and bounded variable-penumbra filtering.
- Settings for distance, split distribution, cascade blending, depth/normal bias, filter quality and cascade visualization.
- Runtime quality changes rebuild shadow resources and refresh descriptors.

The 4096² presets are expensive: four depth layers are allocated. Medium is the safer starting point on constrained GPUs. Existing shadow tests cover settings sanitation, split math, overlap and presets.

**Still required**
- Point/spot shadow support and a local-light shadow allocation strategy.
- Contact shadows and better small-scale grounding.
- Visual validation for acne, peter-panning, shimmering, cascade seams, thin geometry and large scenes.
- Memory and GPU-time measurements for each preset before changing defaults.

### Reflections and indirect lighting

**Already implemented**
- Half-resolution Vulkan SSR using a min/max Hi-Z hierarchy, bounded hierarchical traversal, full-resolution hit refinement and confidence checks.
- Environment IBL fallback for off-screen, occluded, rough or otherwise invalid SSR hits.
- Half-resolution SSGI using screen-space surface gathering, approximate visibility and one diffuse bounce.
- Camera-reprojected SSGI history with depth/normal rejection.
- Depth/normal bilateral upsampling before final composition.

**Still required**
- A dedicated per-object motion-vector buffer. Current SSGI history is camera-reprojected and can reject or ghost on moving geometry.
- Temporal SSR history and rejection/clamping.
- Better disocclusion handling and debug views for history confidence.
- Local/planar reflection probes and broader scene-wide indirect-lighting options.

SSR and SSGI are screen-space approximations. They cannot see hidden or off-screen geometry and are not a substitute for complete scene-wide global illumination.

### Volumetric clouds and atmosphere

**Already implemented in the PC renderer**
- A fullscreen Vulkan sky pass in `shaders/sky.frag`.
- A procedural 3D value-noise density field with broad billows, secondary shapes, high-frequency erosion and a vertical cloud profile.
- Ray intersection against a cloud-altitude slab and a view-ray march with stable interleaved-gradient per-pixel start jitter to avoid time-varying sample flicker.
- Sun-direction light sampling for internal self-shadowing, forward-lit edges/silver lining and ambient fill, using the active scene directional light shared with PBR/CSM.
- Low/Medium/High/Ultra cloud quality budgets, bounded settings and per-project persistence in `Config/EditorSettings.json`.

This is a real procedural volumetric ray marcher. It is not a flat sky texture. It is also not yet the complete weather/cloud pipeline described by the mobile reference.

**Not yet integrated into the PC/Vulkan cloud path**
- The archived Phase 4.2 Perlin-Worley and multi-octave Worley 3D texture volumes.
- Blue-noise texture sampling and the mobile weather/thermodynamic maps.
- A conservative macro-voxel empty-space accelerator.
- Temporal cloud history/reprojection and lower-resolution reconstruction.
- Multiple cloud layers, precipitation and cloud shadows cast onto scene geometry or the directional shadow map.
- A shared weather system that drives atmosphere, clouds, fog and scene lighting.

The assets and Android/OpenGL ES code under `references/phase4.2-clouds/` are technical references only. They are not currently bound to the Windows PC Vulkan renderer. The PC renderer must receive its own Vulkan resources, descriptors, synchronization and quality controls; the Android renderer must not be copied over as a replacement.

## 2. Known documentation drift

Some earlier documents describe an older renderer snapshot. In particular, the engine README and `docs/REALISM_ROADMAP.md` still describe volumetric clouds as future work and understate the current shadow quality controls. Use this audit and the live source code as the current PC renderer baseline until those documents are reconciled.

Relevant source files:
- `src/render/VulkanContext.cpp` and `src/render/VulkanContext.hpp`
- `src/render/CloudSettings.hpp`
- `src/render/ShadowSettings.hpp`
- `src/render/ScreenSpaceSettings.hpp`
- `src/render/PhysicalAtmosphere.cpp` and `src/render/PhysicalAtmosphere.hpp`
- `shaders/basic.frag`, `shaders/sky.frag`, `shaders/ssr.frag`, `shaders/ssgi.frag` and `shaders/depth_pyramid.frag`

## 3. Update plan

### 0.24.A — Photographic material foundation

**Implemented in the renderer-revival branch**
- Material textures now receive a complete CPU-generated mip chain instead of a single mip level.
- sRGB color maps are downsampled in linear light. Their 256-entry decode transfer table is initialized once, avoiding repeated per-texel sRGB decode exponentiation on large textures.
- Linear-data maps and occlusion are downsampled without sRGB transfer.
- Metallic/roughness maps have their own semantic: metallic is averaged linearly, while roughness uses root-mean-square filtering to better preserve microfacet variance across mip levels.
- Normal-map mip levels average decoded vectors and renormalize the result before re-encoding.
- The decoded source pixel buffer is moved directly into the mip chain, avoiding a duplicate base-level image allocation; the finished chain is uploaded through a Vulkan staging buffer.
- Material samplers use linear mip filtering and the highest supported anisotropy up to 16x; GPUs without sampler-anisotropy support retain a valid non-anisotropic path.
- A dedicated CTest target checks mip counts, sRGB filtering, linear-data filtering, metallic/roughness variance, normal renormalization, odd-sized images and invalid input.

**Implemented HDR environment controls**
- The editor can choose a Radiance HDR/RGBE `.hdr` or `.rgbe` panorama from the project.
- Project-relative environment paths are saved in `Config/EditorSettings.json`; absolute paths remain available for external files but are machine-specific.
- Environment intensity and Y rotation are saved per project and applied to diffuse/specular IBL sampling in the PBR shader without regenerating the CPU convolution when either slider moves.
- Clearing the selected HDRI restores the procedural Rayleigh/Mie atmosphere environment.
- Missing or invalid files fall back to the procedural atmosphere instead of leaving a stale environment active.
- HDRI replacement and fallback release old Vulkan images only after the device is idle, avoiding resource leaks and use-after-free during environment changes.
- The visible sky pass samples the same HDR environment cubemap used by PBR IBL, applies the same intensity and Y rotation, and composites the existing volumetric cloud ray marcher over that panorama. The sky descriptor uses the same per-frame draw uniform as the scene; its GLSL block mirrors the complete C++ std140 layout.
- The sky uniform now receives the active scene directional light, so cloud self-shadowing, silver lining, direct PBR lighting and directional CSM use the same sun direction/color instead of a separate hard-coded default.
- HDRI file existence/timestamp checks are throttled to once per second when the requested path and quality are unchanged; selecting a different path or quality is processed immediately.
- Per-project IBL quality profiles are available and sanitized: Performance (64 px environment/prefilter, 8 px irradiance, 32 BRDF LUT, 32 samples), Balanced (128/16/128, 64 BRDF, 64 samples) and High (256/32/256, 128 BRDF, 128 samples).
- Balanced preserves the previous default. Profile changes rebuild the selected HDRI or procedural atmosphere IBL once and are cached by path, file timestamp and profile; invalid profile values fall back to Balanced.
- IBL convolution still runs synchronously on the render thread. High improves environment detail but can cause a visible pause while maps are regenerated; asynchronous CPU convolution and upload scheduling remain future work.

The current HDR image decoder supports Radiance RGBE `.hdr`/`.rgbe`. OpenEXR is not yet supported by this importer, so choose the Radiance HDR download when sourcing an environment from an HDRI library.

**Next**
- A repeatable built-in-mesh reference project now lives at `examples/PhotographicBenchmark`. It contains concrete, wet stone, ceramic, brushed steel, polished chrome, oxidized copper, rubber, clearcoat, an emissive calibration marker and a warm directional sun. The pool-like reflective surface is a material/IBL proxy only; it is not yet a transmissive or simulated water system.
- The benchmark project intentionally includes no third-party textures or HDRI, so it is license-clean and opens with the procedural atmosphere. Add a licensed Radiance HDRI under `Assets/Environment` for photographic environment-lighting comparisons.
- The new `rage_photographic_benchmark_scene_roundtrip` CTest loads the project scene, validates built-in mesh/material/light/camera data, then saves and reloads it to catch serialization and built-in asset regressions.
- Establish a small, licensed CC0 material/HDRI library from Poly Haven and/or ambientCG. Preserve LICENSE/source metadata with imported assets.
- Add material validation views for base color, normal, metallic/roughness, AO and emissive maps; make color-space expectations explicit in import settings.
- Move CPU HDRI decode/convolution to a cancellable background job and stage GPU uploads safely, so changing environments or quality profiles does not stall the viewport.
- Evaluate texture compression and explicit texture-memory budgets before raising default resolution. Keep sensible lower-memory profiles.

**Exit criteria:** the same reference scene demonstrates visibly better distance/oblique-angle material stability and correct PBR response; no mip seams or normal-map shading loss; automated mip tests and Windows CI pass; texture memory and frame time are recorded.

### 0.24.B — Reference scene, diagnostics and measurement

- Preserve the current renderer path as the before/after reference.
- Add repeatable views for material response, direct lighting, cascaded shadows, reflective surfaces, indoor/outdoor transitions, water and cloud close-ups.
- Add pass-level GPU timing where supported, CPU submission timing, resolution tracking and resource-memory estimates.
- Add debug views for HDR, normals/roughness, albedo/metallic, depth/Hi-Z, shadow cascades, SSR confidence, SSGI history and cloud density/transmittance.
- Record captures and frame-time/memory numbers at 1080p and 1440p on at least two GPU tiers.
- Keep optional timing/debug paths disabled or low-overhead in normal editor use.

**Exit criteria:** Release build and CTest pass; Vulkan validation layers show no resource lifetime, descriptor, layout or synchronization errors; baseline captures and measurements are recorded. Do not claim visual improvement without a before/after capture.

### 0.24.C — Physically grounded lighting

- Introduce point and spot light components with finite, validated photometric parameters, range and attenuation.
- Add a bounded local-light data upload path and a documented per-frame light budget.
- Select a light-list strategy appropriate to the current renderer, starting with a small bounded path before considering tiled/clustered lighting.
- Integrate local lights into the existing GGX/clearcoat material response without changing the directional sun/IBL baseline.
- Add Inspector controls, scene serialization, test coverage and light gizmos.
- Improve the HDRI/sky balance so direct sun, environment fill and exposure do not wash out material response.

**Exit criteria:** deterministic light evaluation tests, stable scene save/load, overlapping-light test scenes and measured CPU/GPU cost at several light counts.

### 0.24.D — Contact detail and shadows

- Preserve four-cascade directional CSM as the compatibility path.
- Revalidate cascade fitting, receiver bias and PCSS across quality presets.
- Add contact-shadow/AO detail using the existing depth/normal data, with a tested fallback on hardware where the preferred path is too expensive.
- Add point/spot shadows with a bounded atlas/cubemap allocation policy and explicit memory limits.
- Expose per-light cast-shadow controls and diagnostics for allocation, filtering and cascade selection.

**Exit criteria:** no unacceptable acne, peter-panning, cascade seams or unstable filtering in reference scenes; memory and GPU time remain within documented preset budgets.

### 0.24.E — Reflection and temporal reconstruction

- Add object motion vectors with reset rules for spawn, deletion, teleport, camera cuts and scene reload.
- Add temporal SSR history with reprojection, hit/depth/normal/roughness/confidence validation and neighborhood clamping.
- Reproject SSGI using object motion where available while retaining a camera-only fallback.
- Add planar reflections for selected mirror/water surfaces where SSR cannot provide a complete view.
- Add debug views for motion, disocclusion, history confidence and rejected samples.
- Preserve environment IBL as the fallback for every invalid or off-screen screen-space reflection.

**Exit criteria:** camera pan, moving-object, disocclusion and scene-transition tests show no persistent ghosting or stale reflections; cost and history memory are measured.

### 0.24.F — Water

- Start with a bounded pool/lake surface for the reference scene, then expand toward ocean rendering.
- Evaluate FFT-based ocean waves for large bodies of water, with configurable wave spectrum, wind and quality profiles.
- Add physically coherent Fresnel reflection/refraction, depth tinting, shoreline fade, foam and underwater light absorption.
- Reuse the environment/planar/SSR reflection hierarchy where appropriate instead of introducing a separate renderer.
- Keep water simulation resolution and update frequency under explicit CPU/GPU budgets.

**Exit criteria:** repeatable pool and open-water scenes, stable reflection/refraction at camera angles, frame-time measurements and no reliance on Three.js-only code.

### 0.24.G — Volumetric clouds and weather

- Port the reference Perlin-Worley/Worley volumes and blue-noise sampling into Vulkan-owned 3D/2D resources.
- Keep procedural fallback noise so missing assets or unsupported resource limits never make the sky disappear.
- Improve macro cloud shape, detail erosion, wind continuity and sun-light integration using reference weather/thermodynamic signals where appropriate.
- Add temporal accumulation and a lower-resolution cloud path with depth-aware reconstruction.
- Develop cloud-to-scene shadowing as a separate pass/feature with explicit quality and distance limits.
- Keep cloud quality presets tied to ray budgets, texture memory, viewport resolution and measured frame time.

**Exit criteria:** cloud camera-motion tests, horizon/zenith views, sun-front/back lighting, shadow validation, GPU timing and memory captures across quality presets. A successful shader compile is not visual validation.

## 4. Quality gates and compatibility

Every graphics slice must:
1. Compile in the Windows x64 Release CI workflow, including all affected GLSL shaders.
2. Add automated tests for CPU-side settings, math, serialization and resource planning.
3. Pass Vulkan validation-layer checks on a supported Windows development machine.
4. Be reviewed in repeatable indoor, outdoor, reflective and atmospheric scenes at multiple viewport sizes.
5. Include GPU frame-time and memory measurements before a quality preset is raised.
6. Preserve the raster Vulkan path on non-ray-tracing hardware.

A green CI run verifies compilation and automated tests. It does not prove visual quality or real GPU performance. Those require captures and measurements on actual supported hardware.
