# Point-light cubemap shadow stability

## Current implementation

RAGE PC now has a real Point Light scene component and a Vulkan six-face shadow path. Each scene supports up to four local Point Lights. The renderer stores their depth faces in a 2D array with four six-layer groups at 512×512 per face. Each face camera renders a two-texel guard band beyond the canonical 90-degree cube face. The shader uses explicit cube-face addressing and samples overlapping layers near edges and corners, without requiring the optional Vulkan imageCubeArray feature. The Inspector exposes color, intensity, range, shadow toggle, radial-depth bias, filter radius and sample count. Scene format v10 persists those values and continues to load earlier scene versions.

Each shadow face is rendered from the light position with a projection widened by the configured guard-band footprint (just under 91 degrees at the current 512² tier). The point-shadow fragment shader stores light-centred radial depth (distance to the light divided by the configured range), so all faces share one depth scale. PBR and Toon consume point-light direct illumination with distance attenuation and the point-shadow visibility term.

## Seam-stability contract

1. Render all six faces from one light position using the matching forward/up bases in render/PointShadowCubemap.hpp.
2. Keep the stored comparison value radial: length(worldPosition - lightPosition) / farPlane, clamped to [0, 1]. Do not compare face-local projected Z values.
3. Build a pole-safe tangent/bitangent frame around the normalized light-to-receiver direction.
4. Apply Poisson offsets in direction space. Resolve every tap to an explicit signed face using stable X/Y/Z tie-breaking, then map its canonical UV into the rendered guard band. Never clamp a face-local UV to the original 90-degree edge.
5. In the overlap, compare the radial depths from both adjacent faces (or all three at a corner) and blend their binary occlusion conservatively with a smooth edge weight. Compare each tap before averaging the PCF visibility. Convert filter radius from face texels to an angular footprint.
6. Keep every 2D-array layer in DEPTH_STENCIL_READ_ONLY_OPTIMAL outside a face pass. The first-use barrier initializes all layers; each face render pass transitions its attachment to DEPTH_STENCIL_ATTACHMENT_OPTIMAL and back, with explicit fragment-read/depth-write dependencies.

## Failure modes addressed

- Face-local UV clamping duplicates edge texels and creates a visible seam. The widened face projections include shared rays in both layers, and explicit 2D-array sampling resolves the overlap.
- Comparing perspective depth from independent views creates different scales between faces. All faces store one light-centred radial-distance scale.
- A fixed up axis or abrupt reference-axis switch rotates the Poisson pattern near a pole. A Frisvad orthonormal frame removes the old +/-Y threshold discontinuity and uses a finite fallback only at its singular -Z direction.
- Averaging depth before comparing blockers can hide small occluders. Each sample is compared first, then the binary visibility values are weighted and averaged.
- Descriptor and image-layout disagreement can trigger validation errors or undefined sampling. The full 2D array remains shader-readable between face passes, and render-pass dependencies synchronize sampling with depth writes.

## Automated coverage

rage_point_shadow_cubemap_tests checks all six face bases, face UV round-trips, 120 oriented face-edge probes sampled at five positions per edge, direction-space Poisson taps crossing each tested edge, all eight three-face corners, and agreement between explicit face UV mapping and the actual widened Vulkan view-projection matrices. It also verifies guard-band bounds, tangent-frame orthogonality and continuity around both Y poles, radial-depth consistency and settings sanitization. Scene hierarchy tests also cover Point Light serialization, sanitized render extraction and world-space position propagation.

## Current limits and validation

- Four local Point Lights maximum, 512×512 per face in this first Vulkan tier.
- Point-light filtering currently uses manual Poisson PCF; point-light PCSS and quality tiers are not yet implemented.
- Spot Lights, shadow atlases and contact shadows remain planned.
- Source and CMake wiring are present. A fresh Windows x64 build/CTest run is required for this guard-band revision, and physical Vulkan GPU captures plus validation-layer checks are still required before calling the result visually complete.
- The implementation still needs visual validation on a physical Vulkan GPU. The validation scene should put casters across each of the twelve shared face edges and eight cube corners, then compare hard and filtered shadows at several ranges and resolutions. Do not mark the effect visually complete until those captures and Vulkan validation-layer checks pass.