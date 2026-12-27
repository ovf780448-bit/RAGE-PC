# RAGE Engine — Realism Roadmap

This roadmap orders the requested systems by technical dependency. It is a development plan, not a claim that future systems already exist.

## Milestone 0.7 — Editor and viewport foundation

### Implemented in the current branch
- Viewport rectangle is measured in framebuffer pixels using ImGui's framebuffer scale.
- 3D scene viewport and scissor are constrained to the central editor viewport rather than the entire application window.
- Procedural ground grid is generated as 3D mesh geometry and rendered with the scene pipeline.
- Major grid intervals are visually emphasized.
- World axes are drawn in editor colors: X red, Y green and Z blue.
- Existing fly, orbit, pan, zoom and focus camera controls are retained.

### Remaining in 0.7
- Advanced center/plane gizmo constraints and improved rotation interaction; basic plane handles are now functional.
- FBX/glTF import and material extraction; the current real imported-mesh path is OBJ.
- Undo/redo for future reparenting and component operations; Inspector and entity create/delete history are now functional.
- Grid visibility, grid spacing and snapping controls.
- Viewport orientation widget and camera projection options.
- Hierarchy parenting and drag/drop.
- Undo/redo command history.

## Milestone 0.8 — Scene and component architecture

### Implemented in the PC branch
- Explicit optional Mesh Renderer, Material, Camera, Directional Light and Point Light components alongside Transform.
- Parent/child relationships through stable entity IDs, with drag-and-drop hierarchy editing.
- Recursive local-to-world transform evaluation for rendering, picking, outlines and camera focus.
- Reparenting preserves the entity's world transform and rejects self-parenting/cycles.
- Deleting a parent reparents its children to the removed entity's parent while preserving their world transforms.
- Scene format version 3 serializes parents and component properties, while loading scene versions 1 and 2 for migration.
- Inspector can add/remove core components and edit their initial properties.
- Scene-snapshot undo/redo covers hierarchy edits and component operations.

### Remaining in 0.8
- Parent/child operations for multi-selection and advanced reparent UX.
- Spot Light components, environment and material components.
- Script component registration and runtime execution.
- Autosave and recovery for interrupted editing sessions.

## Milestone 1.0 — Asset pipeline

- Import pipeline for FBX, OBJ and glTF 2.0.
- Texture import for common SDR image formats and HDR environment images.
- Material extraction and creation, including glTF metallic-roughness properties.
- Asset identity, dependency tracking, cache, reimport and actionable error messages.
- Asynchronous import and GPU upload so large assets do not block the editor.
- Validate import/export round-trips with sample assets and corrupted-file tests.

## Milestone 1.1 — High-realism rendering

### Implemented in RAGE PC 0.11
- Per-swapchain-image floating-point HDR scene targets with a supported R16F/R32F format choice.
- Dedicated scene and presentation render passes, with a fullscreen ACES fitted tone-mapping pass.
- Three stabilized directional CSM cascades in a 2048×2048-per-layer depth texture array, with log/linear splits, texel-snapped matrices and manual 3×3 PCF in PBR/Toon.
- Inspector manual exposure control from −5 to +5 EV, applied in linear HDR before ACES.
- Camera-frustum culling for opaque geometry; off-camera candidates remain in the shadow pass so they can cast into camera view.
- Editor UI is rendered after the scene tone-mapping pass.

### Implemented in RAGE PC 0.12 — first advanced-material slice
- Clearcoat is evaluated as a separate dielectric GGX specular lobe with its own roughness.
- Material wetness reduces the underlying surface roughness within a bounded range; dust increases roughness and blends a subtle dust tint.
- Clearcoat, clearcoat roughness, wetness and dust are exposed in the Inspector and round-trip through scene format v6, while versions 1–5 remain loadable.

### Implemented in RAGE PC 0.13 — texture mapping slice
- OBJ import consumes position, UV and normal indices, including negative indices, and generates normalized tangent frames with handedness.
- Procedural cube and imported-mesh Vulkan vertex layouts carry UV and tangent attributes.
- Windows Imaging Component decodes PNG, JPEG, BMP and TIFF into bounded RGBA buffers.
- Vulkan staging uploads create sampled images and transition them to shader-read layout.
- Base-color/emissive maps use SRGB; normal, metallic-roughness and AO maps use UNORM.
- Forward PBR samples base-color, tangent-space normal, metallic-roughness, AO and emissive maps.
- Missing or failed texture paths use valid white/flat-normal fallback textures.

### Implemented in RAGE PC 0.14 — image-based lighting
- Radiance RGBE HDR loader with dimension limits, modern scanline RLE and flat/legacy scanline support.
- CPU environment cubemap conversion from equirectangular HDR.
- Cosine-weighted diffuse irradiance convolution.
- GGX importance-sampled specular prefiltering with a mip chain.
- Split-sum BRDF integration LUT generation.
- Vulkan cube-compatible image upload for environment, irradiance and prefiltered maps; 2D BRDF LUT upload; mip-aware sampling.
- Forward PBR combines diffuse irradiance and prefiltered specular environment lighting with direct Cook-Torrance lighting.
- Content Browser imports an HDR file to Assets/Environment/default.hdr; renderer notices timestamp changes and rebuilds the IBL resources.
- Neutral initialized environment resources keep scenes rendering normally when no HDR environment is assigned.

### Implemented in RAGE PC 0.15 — viewport and gizmo stability
- Camera F-focus frames the selected object's world-space bounds, including scaled and imported geometry.
- Wheel input is clamped per frame and camera zoom has explicit lower/upper bounds.
- Wheel navigation is disabled while hovering viewport toolbar controls or active widgets.
- Selection gizmo pivots use the transformed mesh bounds centre.
- Rotate and scale preserve that pivot in world space, including meshes whose OBJ origin is offset.
- Selection-box edges are clipped against Vulkan's homogeneous clip volume before perspective division.

### Implemented in RAGE PC 0.16 — viewport and shadow stability
- Camera motion is updated before editor selection/gizmo projection, eliminating the one-frame camera mismatch between overlays and the rendered scene.
- Orbit zoom limits follow the selected object's transformed bounds or aggregate visible-scene bounds when no object is selected.
- HDR tone mapping samples the editor viewport's normalized sub-rectangle inside the full-swapchain HDR target, avoiding a full-frame stretch/crop in the central viewport.
- Directional CSM now uses four cascades with log/uniform split blending, overlapping transition coverage and a fade at the final shadow distance.
- Inspector exposes shadow distance, split lambda, cascade blend width, depth bias, normal bias and optional cascade-color visualization.

### Remaining
- Material-map mip-chain generation, anisotropic filtering and material texture hot-reload.
- Async HDR decoding/convolution and GPU upload so environment changes do not stall the render loop.
- Environment intensity/rotation/exposure controls and visual skybox/background rendering.
- Automatic exposure, temporal exposure adaptation and broader color management; manual EV exposure and ACES are implemented.
- Directional and point-light illumination and shadows are implemented; Spot Light illumination is implemented in RAGE PC 0.27. Spot Light shadows remain planned.
- Configurable directional/point shadow-map quality, Spot Light shadows, shadow atlases and contact shadows; directional CSM and seam-aware point-light cubemap PCF are implemented.
- RAGE PC 0.19 has half-resolution Vulkan SSR/SSGI passes, min/max Hi-Z traversal, SSR binary hit refinement and environment-specular fallback, SSGI camera reprojection with depth/normal rejection, and depth/normal bilateral upsampling. Remaining: dedicated motion-vector-aware history for animated objects, temporal SSR filtering, local/planar probes, voxel/probe GI and optional ray-traced quality tiers.
- Temporal anti-aliasing and selected post-processing with quality settings.


### Implemented in RAGE PC 0.24 — Point Lights and seam-aware cubemap shadows
- Added a serializable Point Light component with color, intensity, range, shadow toggle, radial-depth bias, filter radius and sample-count controls. Scene format v10 stores these values while versions 1–9 remain loadable.
- The Inspector can add/remove Point Light components and edit their lighting and shadow settings. New projects receive a starter Point Light.
- The scene renderer gathers up to four visible Point Lights and shares their world-space data with each mesh draw.
- Added a Vulkan cube-compatible depth array with four cube slots (six faces per light), a dedicated render pass/framebuffer per face, a samplerCubeArray binding and explicit initialization/read-write synchronization.
- Each face uses a 90-degree view from the light position. The point-shadow fragment shader stores light-centred radial depth rather than face-local perspective depth.
- PBR and Toon now receive local point-light illumination with inverse-square distance attenuation and a bounded range fade. Shadow taps are offset in a pole-safe tangent frame in direction space; cube sampling automatically selects adjacent faces at edges and corners.
- The filter compares each radial depth sample before weighted visibility averaging, and converts its texel radius to an angular footprint. This avoids clamping a PCF kernel to the current face and avoids averaging depth values before blocker comparison.
- Four local lights are supported at 512×512 per face in this initial tier. Higher resolutions, PCSS for point lights, Spot Lights and atlases remain future work.
- Automated coverage includes six-face orientation and seam math plus Point Light scene serialization/world-space extraction. Windows CI and physical-GPU visual checks are still required before treating the renderer as visually validated.

### Implemented in RAGE PC 0.25 — dynamic sky palette and atmosphere
- Scene format v11 persists zenith/horizon sRGB colors, daily-palette mode, local-time mode, altitude, humidity and aerosol load. Versions 1–10 retain their legacy defaults and remain loadable.
- The fullscreen sky pass blends six zenith swatches, fades to #DFECF7 at the horizon, and layers dawn/dusk/night, altitude thinning and aerosol haze on top.
- Lua exposes `rage.sky` color controls and local `HH:MM` daily schedules with optional smooth transitions.

### Implemented in RAGE PC 0.26 — latitude and seasonal solar cycle
- Scene format v12 persists project latitude and longitude; old scenes default to 0°, 0° and remain readable.
- NOAA's equation-of-time, solar-declination and hour-angle approximation drives true solar time and solar elevation using local date/time, current UTC offset including daylight saving, and east-positive longitude.
- Sunrise, sunset, dawn and twilight now shift with season and project geography. The Inspector shows latitude, longitude and solar-elevation diagnostics; Lua exposes `rage.sky.set_location(latitude, longitude)`.
- The model is a real-time approximation, not a full ephemeris or wavelength-integrated spectral solver. See [SKY_ATMOSPHERE_SCRIPTING.md](SKY_ATMOSPHERE_SCRIPTING.md).

### Implemented in RAGE PC 0.27 — Spot Lights

- Added a serializable Spot Light component with color, intensity, range, inner cone and outer cone angles.
- Spot direction follows the entity's transformed local -Z axis, including parent transforms; rotation in the Inspector aims the light.
- The renderer gathers up to four visible Spot Lights independently of the four Point Lights.
- PBR and Toon receive inverse-square local illumination, a bounded range fade and a smooth inner-to-outer cone transition. Unlit materials remain unaffected.
- Scene format v13 stores Spot Light properties while versions 1–12 remain loadable.
- Inspector supports component creation/removal and editing of color, intensity, range and cone angles, with scene-snapshot undo/redo.
- This slice intentionally does not add Spot Light shadow maps; point-light cubemap shadows and directional CSM remain independent.

## Milestone 1.2 — Atmosphere, clouds and weather

- Physically coherent clear-sky scattering and blue daytime sky.
- Seasonal solar elevation, sunrise/sunset and twilight are implemented; a physically animated moon cycle remains planned.
- Exposure adaptation and night luminance targets that prevent a day-bright night sky.
- Independent controls for fog density, cloud coverage, humidity, precipitation and exposure.
- Weather fields with gradual transitions rather than abrupt color swaps.
- Port the available Phase 4.2 cloud-density, noise-volume and ray-marching reference to Vulkan resource management.
- Temporal accumulation, shadowing and multiple-scattering approximations for volumetric clouds.
- Low/medium/high/ultra quality tiers, memory budgets and performance telemetry.

### Implemented in RAGE PC 0.18 — physical sky and indirect-lighting refinement
- Added a bounded CPU atmosphere model with Rayleigh molecular scattering, Mie phase response, exponential density profiles, an ozone absorption band, planetary ground intersection and a solar disc.
- Atmosphere settings validate their dimensions, sample budgets, radii, scale heights, coefficients and vector inputs before generation.
- Generates an equirectangular floating-point HDR sky and uses the existing IBL convolution path to create the environment cubemap, diffuse irradiance, GGX prefiltered reflection mips and split-sum BRDF LUT.
- Added a Vulkan fullscreen sky pass inside the HDR scene viewport; it samples the environment cubemap with the active camera ray and is drawn before opaque geometry.
- Existing HDR environment import remains supported and can replace the generated default atmosphere environment.
- PBR indirect diffuse visibility now uses a coloured multi-bounce AO approximation; rough specular environment reflections use a view/roughness-aware specular-occlusion term.

### Implemented in RAGE PC 0.19 — screen-space reflections and global illumination
- The opaque Vulkan pass now writes three color attachments: HDR radiance, world-space normal/roughness and albedo/metallic; the depth attachment is stored in a sampled read-only layout.
- Allocates per-swapchain half-resolution SSR and SSGI render targets, frame UBOs, descriptors, samplers, framebuffers and independent graphics pipelines.
- SSR reconstructs world positions from depth and inverse view-projection, traverses a per-swapchain min/max Hi-Z pyramid, refines full-resolution candidate intersections and stores a signed lighting delta with edge/distance/roughness confidence. The compositor replaces the prefiltered environment-specular estimate only where the screen-space hit is reliable.
- SSGI uses deterministic Vogel-disk sampling, world-position reconstruction, normal-facing and distance weights, approximate segment-visibility checks and a one-bounce diffuse estimate.
- SSGI history is reprojected through the previous camera view-projection and accepted only when previous depth and world normals agree; history weight is exposed in the Inspector.
- Both half-resolution effects are reconstructed with a full-resolution depth/normal bilateral upsample. The Render Graph runs the Hi-Z build, SSR, SSGI and composition after opaque geometry and before ACES.
- Editor controls independently enable/tune SSR and SSGI, including max distance, thickness, radius, strength and SSGI history weight.
- All passes use ordinary Vulkan rasterization, sampled depth and fragment shaders. No hardware ray tracing feature, acceleration structure or RT-capable GPU is required.

### Remaining after 0.19
- Screen-space effects only represent opaque surfaces visible in the current camera frame. SSR falls back to environment IBL for off-screen, occluded or invalid hits; SSGI cannot gather hidden/off-screen emitters.
- SSR has no temporal reflection-history filter yet. SSGI uses camera reprojection with depth/normal rejection, but there is no dedicated object motion-vector buffer, so fast-moving geometry can still produce ghosting or history rejection.
- SSGI is a half-resolution single-bounce screen-space estimate, not full scene-wide GI. Voxel GI, probe/DDGI, multi-bounce transport and optional ray-traced GI remain future tiers.
- No physical-GPU image-quality or frame-time measurements have been recorded for this milestone. Windows CI compilation and unit tests do not replace visual validation on actual GPUs.


## Milestone 1.3 — Runtime and production tools

- Physics integration and collision debugging.
- Skeletal animation and animation state tooling.
- Audio sources, spatial audio and mixers.
- Script editor and runtime with safe reload and debugging.
- Profiler, GPU timings, memory reports and project build/package pipeline.

## Milestone 1.4 — Core runtime foundations

### Implemented as initial reusable modules in RAGE PC 0.11
- Monotonic frame clock with bounded Delta Time.
- GLFW keyboard/mouse/gamepad polling abstraction for the current Windows desktop platform.
- Thread-safe binary resource cache and worker job queue with futures and idle synchronization.
- Physics baseline: sphere rigid bodies, gravity, ground-plane response, sphere/sphere collision and raycast; Rigid Body is editable in Inspector and serialized in scene format v5.
- Transform-keyframe animation clip sampling and playback.
- A* pathfinding over an explicit navigation graph.
- Native C++ script lifecycle callbacks with exception isolation and per-entity status.
- Windows WAV playback baseline and UDP datagram send/receive transport.
- Localization catalogs with locale selection and English fallback.
- CPU scoped profiler, frame input replay data model, generic type-indexed ECS registry.
- UI canvas hierarchy/layout/hit-testing data model, asset-copy cooker with output path checks, and Windows crash minidumps.
- Camera frustum culling on opaque geometry.

### Still planned before calling these production systems
- Full cross-platform OS backends, touch/gamepad action maps and input recording from live hardware.
- General rigid-body solver, convex/mesh colliders, constraints, character controller and ragdolls.
- Skeletal animation, blend trees, IK and animation graph editor.
- Lua/C# runtime or visual scripting, debugger and hot reload.
- Audio mixer, multiple voices, streaming, spatial audio and effects.
- Real runtime-rendered UI/HUD with text/font, responsive layout and input routing.
- Replication protocol, prediction/interpolation, reliability, session management and matchmaking.
- True world-cell streaming, occlusion culling, mesh LOD and asynchronous GPU residency.
- Asset format conversion/compression/cooking, reflection metadata generation, telemetry transport and deterministic full simulation replay.

## Quality and validation gates

Every milestone must pass:
1. Windows x64 compile and link in CI.
2. Automated unit/integration tests for its data and resource lifetime.
3. Vulkan validation-layer checks on a supported development machine.
4. Visual test scenes at multiple resolutions and viewport aspect ratios.
5. Performance and memory measurements on more than one GPU tier.

The baseline should remain usable without hardware ray tracing. Advanced effects can scale up on high-end GPUs, but should degrade gracefully on more modest hardware.

## Current limitation

CI compilation does not prove correct visual output. Grid visibility, camera behavior, imported materials, lighting, cloud appearance and performance must be inspected in the running editor on physical PC hardware before being marked visually complete.

## Open-world runtime direction

The open-world requirements belong to systems that consume the scene and asset architecture but must not be coupled to the renderer:
- **World streaming:** cell/sector manifests, spatial indexes, async disk-to-CPU loading, GPU residency budgets, prioritization by camera/player distance and predictable unload fences.
- **Traffic and crowds:** lightweight simulation agents, LOD tiers, deterministic scheduling, navigation/road graphs and event-driven behavior; only nearby agents receive full animation/physics.
- **Vehicle physics:** a dedicated physics layer for suspension, tire forces, traction, collision shapes and vehicle-specific constraints, independently testable from rendering.
- **Combat and wanted response:** gameplay modules for perception, cover queries, factions, ballistic simulation and police response state machines.
- **Missions/economy/persistence:** data-driven quest graphs, inventories, world-state save data and transactional save versioning.
These are roadmap systems, not implemented in the current 0.11 renderer milestone.
