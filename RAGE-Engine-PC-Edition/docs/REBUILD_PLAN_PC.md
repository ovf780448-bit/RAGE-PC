# RAGE Engine — PC rebuild plan
This branch is a clean Windows 10/11 x64 implementation. Android/Kotlin and OpenGL ES runtime code are not copied. Systems are redesigned around C++20, Vulkan and desktop workflows.

## Rebuilt editor foundation
- Native desktop window and Vulkan renderer.
- Dear ImGui integrated into the Vulkan render pass.
- Scene hierarchy, Inspector, mesh/empty/camera/light entity kinds.
- Versioned scene serialization, project Assets tree and Content Browser.
- Render instances generated from scene entities rather than a hard-coded rotating cube.

## Mobile graphics reference to rebuild
The Android branch currently exposes the Phase 4.2 graphics package:
- RageShaders.kt: cloud density, vertical density profiles, ray marching, Beer-Lambert integration and cloud lighting.
- NubisAtmosphereSystem.kt: procedural weather/thermodynamic maps and cache lifecycle.
- RageGlRenderer.kt: texture uploads, uniforms and renderer lifecycle.
- cloudNoiseBase.bin: 128 x 128 x 128 RGBA8 volume.
- cloudNoiseDetail.bin: 64 x 64 x 64 RGBA8 volume.
- cloudBlueNoise64.bin: 64 x 64 single-channel tile.

The desktop implementation will use Vulkan images, descriptor sets, explicit resource lifetime and temporal rendering. The mobile archive is a graphics subsystem reference, not a complete source tree for every editor feature.

## Engine systems to build
1. Full entity-component architecture, parent/child scene graph and undoable editor commands.
2. Mesh primitives, mesh import, materials and texture import.
3. Transform gizmos, multiple viewports, asset drag-and-drop and project settings.
4. Physically based materials, image-based lighting and shadow maps.
5. Desktop atmosphere and volumetric cloud renderer based on Phase 4.2 source.
6. Physics, audio, animation, scripting and packaging tools.
7. GPU quality profiles and async asset streaming.

A feature is complete only after implementation and a successful Windows build; visual quality requires validation on a real Vulkan PC.
