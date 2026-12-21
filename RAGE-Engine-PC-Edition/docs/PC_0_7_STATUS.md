# RAGE PC Edition 0.11 — CSM, EV Exposure and Runtime Foundations

## Implemented in source
- Data-driven Render Graph with resource read/write declarations, explicit pass dependencies and topological scheduling.
- Graph validation rejects read-before-produce resources, unknown dependencies and dependency cycles.
- Current frame graph schedules directional shadows, HDR opaque geometry, ACES tone mapping and editor overlay as explicit ordered passes.
- Floating-point HDR targets are allocated per swapchain image, with a fullscreen ACES fitted transform before presentation.
- Three directional CSM cascades are stored in a 2048×2048-per-layer depth texture array, using log/linear splits and texel-snapped light matrices.
- The PBR/Toon shader selects a cascade by camera depth and samples it with manual 3×3 PCF.
- Inspector has a manual −5 to +5 EV exposure control applied to linear HDR before ACES.
- Opaque geometry is camera-frustum culled; the shadow pass continues rendering off-camera shadow casters.
- Per-entity, per-frame Vulkan uniform buffers and descriptor sets carry material/light data without exceeding Vulkan's guaranteed push-constant size.
- Material shading selection: PBR, Toon and Unlit.
- PBR baseline: direct directional-light Cook-Torrance/GGX BRDF approximation, metallic, roughness, AO and emissive contribution.
- Toon baseline: three discrete diffuse lighting bands.
- Unlit baseline bypasses direct lighting.
- Scene directional-light properties are supplied to the renderer.
- Scene version 5 serializes the Rigid Body component as well as materials and hierarchy; versions 1–4 remain loadable.
- Rigid Body component fields are exposed in the Inspector and synchronized with the PhysicsWorld simulation.
- Inspector exposes shading selection per material.

## Runtime foundation modules

- Bounded monotonic frame clock, input polling for keyboard/mouse/gamepad, binary resource cache, worker job queue and CPU scoped profiler.
- Sphere-based gravity/collision/raycast physics; transform keyframe animation; A* navigation graph; native C++ script callbacks.
- Windows WAV playback; UDP datagram transport; localization catalogs; input frame replay data.
- Separate generic ECS registry, UI canvas/hit-testing model, asset-copy cooker with path validation and Windows minidump crash reporting.
- Foundation CTest covers ECS/UI, asset cooker, frustum tests, time, jobs, resource cache, physics, animation, A*, script callbacks, localization, replay and profiler.
- These are starter systems, not parity with mature engines. Detailed limitations are in README and REALISM_ROADMAP.

## Explicit limitations
- PBR is not yet full high-end PBR: no IBL, global illumination, local-light shadows, subsurface scattering or anisotropic shading. Current CSM has three cascades but no cascade blending, stabilization visualization controls or local-light shadows.
- Toon does not yet have outline passes, hand-painted texture authoring or stepped animation.
- Texture paths are metadata; GPU texture loading and sampling are not connected.
- The Render Graph now coordinates separate Vulkan shadow, HDR-scene and presentation render passes, but it does not yet own a general transient-image allocator, automatic barrier compiler, compute passes or a configurable post-process stack.
- ACES uses a manual exposure EV multiplier from the Inspector; automatic exposure, temporal adaptation and HDR display output are not implemented.
- Full world streaming, vehicle simulation, crowd/traffic AI, production multiplayer, particles/VFX, skeletal animation and gameplay systems remain future work.

## Validation
- Windows x64 compile/link and shader compilation are run through GitHub Actions.
- CTest contains scene/component serialization tests, render graph dependency tests and runtime foundation tests (including Rigidbody scene round-trip).
- CI does not prove visual correctness. Inspect the PBR and Toon materials on real Vulkan hardware and run Vulkan validation layers before calling this renderer visually complete.
