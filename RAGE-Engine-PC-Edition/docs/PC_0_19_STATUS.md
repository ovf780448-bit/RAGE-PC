# RAGE PC Edition 0.19 — Screen-Space Reflections and Global Illumination

## Render path added

1. Opaque Vulkan geometry writes the HDR color target plus:
   - G-buffer 1: world-space normal (RGB) and perceptual roughness (A).
   - G-buffer 2: base albedo (RGB) and metallic (A).
   - Sampled depth attachment in depth-stencil read-only layout.
2. Two separate half-resolution targets are allocated per swapchain image: SSR reflection delta and SSGI diffuse bounce.
3. Per-swapchain uniform buffers and descriptor sets bind view/projection matrices, camera position, viewport rectangle, full-resolution screen dimensions, HDR scene, depth, G-buffer, environment prefilter and BRDF LUT.
4. Independent fullscreen Vulkan graphics pipelines execute SSR and SSGI after opaque geometry and before ACES presentation.
5. The ACES composite samples the two half-resolution lighting results and applies their independent strengths before exposure and tone mapping.

## SSR algorithm

- Reconstructs the current surface world position from sampled depth and inverse view-projection.
- Builds a reflection direction from camera-to-surface view direction and G-buffer normal.
- Marches a bounded, quadratically spaced sequence of points through screen space and compares projected depth with the depth buffer.
- Refines candidate intersections using binary subdivision.
- Rejects hits outside the editor viewport and fades confidence near screen edges, long ray distances and rough surfaces.
- Computes a split-sum BRDF-weighted screen reflection and stores a signed delta from the environment-prefilter fallback. This avoids simply adding a second environment reflection over the existing IBL result.

## SSGI algorithm

- Uses deterministic Vogel-disk samples around each half-resolution output pixel.
- Reconstructs sample positions and normals from depth and G-buffer data.
- Weights contributions by receiver/source facing, world distance and sparse depth-based segment visibility checks.
- Estimates one diffuse bounce from radiance already present in the HDR scene and applies the receiver diffuse BRDF.
- Uses metallicity to reduce specular-dominated source contributions and clamps extreme HDR samples for stability.

## GPU compatibility

SSR and SSGI require only Vulkan 1.2 rasterization, fragment shaders, sampled color/depth images and ordinary graphics pipelines. There is no dependence on Vulkan ray-tracing extensions, acceleration structures, inline ray queries or an RT-capable GPU. The environment cubemap continues to provide the reflection fallback when screen-space intersections are unavailable.

## Editor controls

Inspector → Render Settings includes independent SSR/SSGI enable switches, SSR maximum distance and thickness, SSGI sample radius, and separate strength controls. Disabled effects skip their expensive shader loops.

## Limitations — not claimed as complete GI

- SSR and SSGI only know about the currently visible opaque G-buffer. They cannot see off-screen objects, hidden surfaces, transparent objects or geometry not drawn into the current frame.
- SSR currently uses bounded linear ray steps plus binary refinement. A hierarchical-Z/depth-pyramid traversal and tile classification are not yet implemented.
- No temporal history/reprojection, camera-cut/disocclusion rejection, temporal denoising or bilateral upsampling is implemented. The targets are half resolution and currently upscale through the normal sampler.
- SSGI is a noisy low-resolution one-bounce screen-space approximation, not voxel GI, probe GI, path tracing or complete scene-wide multi-bounce global illumination.
- Hardware ray tracing remains an optional future tier; the base SSR/SSGI implementation does not need it.

## Research references studied

The implementation follows publicly documented rendering patterns and does not copy or vendor their engine code:

- The Forge: screen-space reflection sample with ray intersection and resolve stages — https://github.com/ConfettiFX/The-Forge/tree/master/Examples_3/Unit_Tests/src/10_ScreenSpaceReflections
- Wicked Engine: SSR/SSGI compute shaders and depth-hierarchy/temporal stages — https://github.com/turanszkij/WickedEngine/tree/master/WickedEngine/shaders
- Falcor: G-buffer guide separation for depth, normals, albedo and specular material data — https://github.com/NVIDIAGameWorks/Falcor/tree/master/Source/RenderPasses/GBuffer
- NVIDIA RTXGI-DDGI was reviewed as a contrast: dynamic DDGI probe updates rely on ray-tracing support; this PC base path instead uses rasterized screen-space effects so GPUs without RT remain supported.

## Validation

- rage_screen_space_tests checks the validated setting ranges and invalid-value sanitization.
- CMake compiles both new SSR/SSGI shaders with the same Vulkan SDK glslc used for the editor shaders.
- Windows x64 Release CI compiles the editor and runs all CTest targets.
- Visual inspection, Vulkan validation-layer checks and frame-time profiling on physical GPUs remain required.