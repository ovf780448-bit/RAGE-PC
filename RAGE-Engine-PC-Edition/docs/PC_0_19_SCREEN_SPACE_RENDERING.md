# RAGE PC Edition 0.19 — Screen-Space Reflections and Global Illumination

## GPU pipeline

The screen-space effects are implemented as independent Vulkan render passes and do not require a hardware ray-tracing API.

1. **Opaque geometry / G-buffer:** the scene pass writes HDR scene radiance, world-space normal plus roughness, albedo plus metallic, and a sampled depth attachment.
2. **Depth hierarchy:** a per-swapchain min/max depth pyramid is built with one framebuffer/pass per mip. Odd source edges are included in the final destination texels so the hierarchy remains conservative.
3. **SSR:** a half-resolution fullscreen pass reconstructs world-space position, traces the reflected view ray through the min/max hierarchy, descends to full resolution, refines candidate hits and rejects low-confidence/rough/edge hits. It writes a signed lighting delta, replacing the matching prefiltered environment-specular estimate instead of adding a duplicate reflection layer.
4. **SSGI:** a separate half-resolution pass gathers deterministic Vogel-disk screen samples. It reconstructs sample positions/normals, applies receiver/source hemisphere weights, distance falloff and approximate segment-visibility rejection, then estimates one diffuse bounce.
5. **SSGI temporal accumulation:** current world positions are projected through the previous view-projection. History is accepted only when the previous depth and world-space normal agree. History color is clamped around the current estimate before blending.
6. **Composition:** SSR and SSGI are reconstructed to viewport resolution using depth/normal bilateral upsampling. The compositor applies SSGI diffuse contribution and the confidence-weighted SSR delta to HDR before exposure and ACES tone mapping.

## Dedicated resources

- Per-swapchain half-resolution HDR SSR target.
- Per-swapchain half-resolution HDR SSGI/history target.
- Per-swapchain min/max Hi-Z image with per-mip views and framebuffers.
- Screen-space uniform buffers and descriptor sets.
- Dedicated SSR, SSGI and depth-pyramid graphics pipelines.
- Independent screen-space render pass and samplers.
- Previous-frame camera matrix, viewport transform, SSGI history index and validity state.

## Editor controls

- SSR enable, max trace distance, thickness and strength.
- SSGI enable, screen-space radius, strength and temporal history weight.
- Reset control for the screen-space settings.

## Hardware compatibility

The path uses Vulkan 1.2 graphics pipelines, fragment shaders, sampled depth, color attachments and ordinary texture sampling. It does not query or require VK_KHR_ray_tracing_pipeline, VK_KHR_acceleration_structure, ray queries, DXR or an RTX GPU. It therefore has a raster-only fallback path on conventional GPUs.

## Known limitations

- SSR and SSGI only see opaque surfaces represented in the current frame G-buffer. Off-screen or occluded content cannot be recovered; SSR falls back to environment IBL.
- SSR does not yet have its own temporal reflection-history filter.
- SSGI temporal reprojection uses camera motion and depth/normal validation, but no dedicated per-object motion-vector attachment exists yet. Fast-moving objects may cause history rejection or ghosting.
- SSGI is one-bounce, half-resolution and screen-space. It is not voxel GI, DDGI, full-scene multi-bounce GI or path tracing.
- There is no local/planar reflection-probe system in this milestone.
- CI proves Windows x64 compilation, shader compilation and automated tests. It does not prove image quality or performance on a physical GPU.

## Validation

The Windows x64 Release workflow builds the editor and compiles ssr.frag, ssgi.frag and depth_pyramid.frag to SPIR-V, then runs the full CTest suite. The current main-branch run completed successfully:
https://github.com/vgprisma19-spec/Rage-Engine-PC-Edition/actions/runs/49816671489
