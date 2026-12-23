# Point-light cubemap shadow stability

## Scope of this slice

This change establishes and tests the seam-safe math contract for point-light cubemap shadows. It does **not** claim that Point Lights are already rendered by the PC engine: the current Vulkan scene path still has only a Directional Light component and four directional CSM layers. The six-face GPU resources, per-face depth render pass, Point Light scene component, descriptor bindings and direct-light contribution remain a separate integration milestone.

## Required rendering contract

1. Render all six 90-degree faces from one light position using the matching forward/up bases in \`render/PointShadowCubemap.hpp\`.
2. Keep the depth representation radial. The point-shadow fragment stage must write \`length(worldPosition - lightPosition) / farPlane\` to \`gl_FragDepth\`, clamped to [0, 1]. The perspective projection still clips geometry to the configured near/far range, but the stored comparison value must not be face-local projected Z.
3. At shading time, use the normalized receiver-to-light direction as the cube lookup vector. Build a tangent/bitangent frame around that direction and apply Poisson offsets in direction space:
   \`sampleDirection = normalize(direction + (tangent * offset.x + bitangent * offset.y) * tan(angularRadius))\`.
4. Sample the cubemap at each perturbed direction and compare each radial depth sample before averaging the visibility results. The hardware cube lookup selects the adjacent face automatically; do not offset a single face's UV and clamp the result at [0, 1].
5. Convert the filter radius from texels to an angular radius using the face resolution. This keeps the filter footprint continuous as samples cross edges and corners.

## Failure modes addressed by the contract

- Face-local UV clamping would duplicate edge texels and produce a hard seam. Direction-space taps cross into the neighboring face instead.
- Comparing perspective depth values from independently oriented 90-degree projections gives different depth scales near face transitions. Radial depth uses the same light-centred distance on all six faces.
- A fixed world-up vector creates an unstable tangent basis near the cube's vertical directions. The helper switches reference axes before the cross product becomes degenerate.
- Averaging filtered depth values before comparing them can erase small blockers. Each sample is compared first, then the binary visibility values are weighted and averaged.
- Non-finite vectors and settings are normalized or clamped to deterministic safe values.

## Automated coverage

\`rage_point_shadow_cubemap_tests\` checks all six face bases, face UV round-trips, shared-edge orientation, a PCF tap that crosses +X into -Z, stable direction offsets at face centres/edges/corners, radial-depth consistency and settings sanitization.

## Remaining integration work

The seam helpers become active only when the renderer adds a Point Light component and the six-face Vulkan shadow pass. That pass must allocate a cube-compatible depth image with six layers, render each face, synchronize depth writes before fragment sampling, bind a cube sampler, and release/rebuild all six-layer resources safely when quality or resolution changes. A real GPU validation scene should place blockers directly across each shared face edge and all eight corners, then inspect both hard shadows and PCF/PCSS transitions at multiple resolutions.
