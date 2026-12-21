## Desktop project manager, audio, effects and configuration

The desktop application now starts in the project manager rather than creating and opening an implicit scene in the process working directory.

### Project manager
- Create a project from a name and parent folder, or open an existing `RAGEProject.json` manifest.
- New projects receive isolated `Assets`, `Config`, `Builds` and `Cache` folders, a manifest, and a startup scene containing a cube and directional light.
- Recent projects are persisted under the current Windows user profile and reopen with a single click.
- The editor can return to the project manager after saving the current scene and project settings.
- Scene and editor settings are written inside the active project rather than into a shared working-directory `Assets` folder.

### Audio workspace
- WAV import copies assets to the active project's `Assets/Audio` directory and avoids overwriting existing files.
- WAV previews support play, pause, resume, stop, looping and a volume control using the Windows MCI wave-audio backend.
- Scope: this is an editor preview channel, not yet a multi-voice or spatial audio runtime for placed Audio Source components.

### Effects workspace
- Controls are connected to the existing raster SSR and SSGI renderer settings: enable/disable, SSR distance/thickness/strength, SSGI radius/strength/history weight, and HDR exposure.
- These controls do not claim to add temporal SSR reconstruction or per-object motion-vector reprojection; those remain a separate later milestone.

### Project configuration
- Editor UI scale and audio preview volume are exposed in the Config tab.
- The project settings file `Config/EditorSettings.json` stores exposure, shadow quality/filter/PCSS values, SSR/SSGI parameters, UI scale and audio preview volume.
- The active scene and editor settings are saved when leaving for the project manager and during orderly application shutdown.

## Shadow system status

The current branch now contains the first complete configurable directional-shadow pass:

- Four cascaded directional maps with logarithmic/uniform split blending, overlap between adjacent cascades, texel-snapped projection centers, and scene-caster-aware light-space depth fitting.
- Per-quality map resolutions: Low 1024², Medium 2048², High 4096², and Ultra 4096². Resolution changes rebuild the Vulkan shadow image, per-cascade framebuffers and pipeline after waiting for the device, then refresh the live draw descriptors.
- Three selectable receiver filters: single-sample hard shadows, configurable Poisson PCF, and optional PCSS with a blocker search and variable penumbra filter.
- Editor controls for preset, filter type, CSM distance/split/blend, receiver bias, PCF radius, PCSS light size, blocker/filter sample counts, and cascade debug colors.
- Filtered depth reads are manual comparisons against a nearest-sampled depth array, so PCSS does not rely on optional Vulkan depth-comparison sampling support.

The 4096² presets allocate four depth layers. This is a high-memory option; Medium (2048²) is the safer starting point on GPUs with constrained memory. Hardware validation is still required for image allocation, visible acne/peter-panning balance, and the visual softness of PCSS across different depth formats and scenes. A source-level implementation is not being presented as a visually validated result until the Windows build and GPU tests pass.

# RAGE PC 0.20 — Temporal Reconstruction, Scene Authoring and Lighting

Status: implementation branch in progress. This document separates verified work from planned systems; a feature is not considered complete merely because its settings panel or data type exists.

## Implemented in this branch

### Configurable directional shadow system
- Four cascaded shadow maps with logarithmic/uniform split distribution, overlap for cascade blending, texel-snapped projections, and fitted light-space depth ranges that account for nearby shadow casters.
- Resolution presets: Low 1024², Medium 2048², High 4096² and Ultra 4096² per cascade. A runtime preset change waits for the device, rebuilds shadow images, views, per-cascade framebuffers and the shadow pipeline, then refreshes draw descriptors.
- Selectable Hard, Poisson PCF and optional PCSS receiver filters. PCSS performs blocker search followed by variable-radius filtering. Manual depth comparisons keep the filter path independent from hardware comparison sampling.
- Editor controls expose preset, filter, CSM distance/split/blend, depth and normal bias, PCF radius, PCSS light size, blocker/filter sample counts and cascade visualization.
- The 4096² modes have significant memory cost. Medium is the safer fallback on memory-constrained GPUs. Visual artifacts, bias tuning and PCSS softness still require Windows GPU validation.

### Existing systems retained
- Four cascaded directional shadow maps and cascade blending.
- Exposure/ACES controls.
- Hi-Z traversal, SSR and SSGI screen-space passes.
- Raster-only rendering path; no hardware ray tracing is required.

## Remaining 0.20 graphics work

### 1. Object motion vectors
- Add a dedicated RG16F motion-vector render target to the opaque G-buffer.
- Store previous model transform per entity, not only previous camera view-projection.
- Compute velocity from current and previous clip-space positions, with jitter compensation.
- Reset velocity/history on spawn, deletion, teleport, scene reload, resize and camera cut.
- Add a debug view for vector magnitude and invalid/disoccluded pixels.

### 2. Temporal SSGI
- Reproject history using per-pixel motion vectors.
- Validate history using depth, world normal, material/object identity and disocclusion.
- Clamp history in a neighborhood color box and reduce accumulation for high velocity.
- Keep a camera-only fallback when a surface has no valid object motion.

### 3. Temporal SSR
- Add separate reflection history targets and ping-pong resources.
- Reproject with motion vectors; validate hit distance, depth, normal, roughness and confidence.
- Filter only valid reflection radiance and retain environment IBL for misses/off-screen samples.
- Add controls for history weight, rejection and debug visualization.

### 4. Shadow system — full redesign target
The current 4-cascade implementation remains the compatibility baseline. The complete redesign should be introduced behind a selectable shadow backend and only replace the baseline after validation:
- Stable practical/logarithmic cascade splits and camera-frustum fitting.
- Per-cascade light-space bounds fitted to actual caster/receiver ranges.
- Texel snapping with conservative caster margins.
- Receiver-plane depth bias and normal offset expressed in texel/world units.
- Rotated Poisson or optimized PCF kernels, with configurable quality tiers.
- Optional contact-hardening PCSS for soft directional shadows, with blocker search and bounded sample counts.
- Cascade overlap blending and cascade visualization.
- Explicit shadow quality presets (Low/Medium/High/Ultra) that control resolution, filtering and distance.
- Optional VSM/EVSM only after precision, light-bleeding and memory trade-offs are measured.
- Keep a raster depth-map path for GPUs without ray tracing.
- Validate acne, peter-panning, shimmering, cascade seams, thin geometry and large outdoor scenes.

The 4096² + weighted 5x5 PCF change in this branch is an initial quality improvement, not the full redesign above. It increases shadow-map memory and sampling cost; benchmark before making it the default on low-memory GPUs.

## Scene authoring and primitive catalog

The hierarchy now exposes a built-in catalog with independently generated triangle meshes for Cube, Plane, UV Sphere, Cylinder, Cone and Torus. The geometry carries per-face/surface normals, UV coordinates and bounds; the catalog is covered by automated geometry sanity tests. The remaining catalog expansion is:
- Icosphere, capsule and quad, plus light/camera/audio-listener creation from the same catalog.
- Camera, directional/point/spot lights, empty/group and audio listener.
- Per-primitive collision defaults that can be edited in the inspector.
- Undo/redo, duplicate, rename, delete, transform reset and drag/drop parenting.
- Primitive generation should use shared immutable mesh resources where possible rather than duplicate GPU buffers per instance.

Imported OBJ remains supported; model import should eventually add glTF 2.0 (GLB) with materials, skeletons and animation.

## Project manager and workspace

The PC editor currently enters directly into the scene workspace. Add a project launcher before the editor:
- Create project from a template, choose name and directory.
- Open existing project by selecting its project manifest.
- Recent projects list with last-opened timestamp and missing-path detection.
- Rename/remove from recent list without deleting project files.
- Project settings: renderer, asset paths, build target, window, input, physics and audio.
- Project manifest versioning and migration; relative paths; safe autosave and recovery.
- A project browser should not assume the mobile interface source is available. Match its project-management workflow where known, but use a native desktop layout until the exact mobile reference is supplied.

## Engine systems and editor panels

The codebase has foundational modules, but the editor currently labels several panels as planned. Each panel must connect to real data and runtime services before being marked complete.

- **Scripts:** language/runtime decision, script asset creation, attach/detach, exposed properties, compile diagnostics, lifecycle callbacks, hot reload and sandboxed execution.
- **UI:** canvas, anchors/layout, text/image/button controls, event routing, scaling and runtime preview.
- **Effects:** post-process stack, bloom, color grading, depth of field, motion blur, volumetrics and per-effect enable/quality controls.
- **Audio:** asset browser, source/listener components, spatialization, buses, mixer, attenuation curves, playback preview and device settings.
- **Physics:** rigid bodies, static/kinematic bodies, colliders, layers/masks, materials, constraints and fixed-step simulation.
- **Animation:** skeletal clips, animator state machine, blend trees, root motion, events and animation preview.
- **AI:** navigation data, agents, perception and behavior graph/state machine.
- **Networking:** transport abstraction, sessions, replication, serialization and authority model.
- **Tools:** asset import settings, build profiles, profiler, logs, validation and project preferences.

## Acceptance and validation gates

Do not call 0.20 complete until:
1. Windows x64 Release build and shader compilation pass.
2. CTest covers motion-vector math, temporal rejection, project manifest migration, primitive geometry and shadow split/fitting math.
3. Vulkan validation layers report no lifetime, descriptor, layout or synchronization errors in the new passes.
4. Debug views show motion vectors, history confidence, SSR history and cascade index.
5. Visual tests cover fast camera pans, animated objects, disocclusion, thin geometry, outdoor scenes and indoor scenes.
6. GPU timing and memory are measured at 1080p and 1440p on at least one non-RT GPU and one lower-memory GPU.

## Compatibility policy

All core rendering features in this milestone must remain usable on conventional Vulkan raster GPUs. Hardware ray tracing may be an optional future backend, never a requirement for SSR, SSGI, CSM, temporal reconstruction or project editing.
