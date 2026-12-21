# RAGE PC Edition — Architecture Notes

## Platform contract

- Windows 10/11 x64.
- C++20, CMake, Visual Studio 2022.
- Vulkan 1.2 baseline.
- GLFW 3.4 using its Win32 backend.

## Subsystem boundaries

- core: startup/shutdown order and engine loop.
- platform: window, input, filesystem, timing, OS integration.
- render: Vulkan instance/device/surface/swapchain and GPU resources.
- scene: scene graph, transforms, cameras, lights, renderable components.
- assets: import pipeline, content cache, asynchronous streaming.
- editor: panels, commands, selection, gizmos, viewport.
- atmosphere: weather fields, cloud density model, volume textures, atmosphere integration.

## Rendering quality strategy

The baseline must work without hardware ray tracing. Use rasterization, PBR, cascaded shadow maps, image-based lighting, and screen-space/temporal effects as the scalable foundation. Hardware ray tracing is an optional tier selected only after checking device extensions and features.

## Porting the Phase 4.2 cloud system

The exact Phase 4.2 archive contains these Android/OpenGL ES source references:
- RageShaders.kt: cloud density, vertical profiles, ray marching, Beer-Lambert integration, lighting.
- NubisAtmosphereSystem.kt: procedural weather and thermodynamic map generation and cache lifecycle.
- RageGlRenderer.kt: texture upload, uniforms, and renderer lifecycle.
- cloudNoiseBase.bin: 128^3 RGBA8 volume, 8 MiB.
- cloudNoiseDetail.bin: 64^3 RGBA8 volume, 1 MiB.
- cloudBlueNoise64.bin: 64^2 single-channel blue-noise tile, 4 KiB.

These files were verified in the Phase 4.2 source archive. The desktop port must translate GLSL ES to Vulkan GLSL, replace Android/OpenGL resource ownership, and preserve volume channel layout. Validate visual equivalence with deterministic camera/weather test scenes before adding new cloud features.
