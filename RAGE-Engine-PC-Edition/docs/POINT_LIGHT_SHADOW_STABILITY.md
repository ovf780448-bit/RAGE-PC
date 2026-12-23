# Point-light cubemap shadow stability

## Current implementation

RAGE PC now has a real Point Light scene component and a Vulkan six-face shadow path. Each scene supports up to four local Point Lights. The renderer stores their depth faces in a cube-compatible array with four cube slots and six layers per light at 512×512 per face. The Inspector exposes color, intensity, range, shadow toggle, radial-depth bias, filter radius and sample count. Scene format v10 persists those values and continues to load earlier scene versions.

Each shadow face is rendered from the light position with a 90-degree projection. The point-shadow fragment shader stores light-centred radial depth (distance to the light divided by the configured range), so all faces share one depth scale. PBR and Toon consume point-light direct illumination with distance attenuation and the point-shadow visibility term.

## Seam-stability contract

1. Render all six faces from one light position using the matching forward/up bases in render/PointShadowCubemap.hpp.
2. Keep the stored comparison value radial: length(worldPosition - lightPosition) / farPlane, clamped to [0, 1]. Do not compare face-local projected Z values.
3. Build a pole-safe tangent/bitangent frame around the normalized light-to-receiver direction.
4. Apply Poisson offsets in direction space, then sample the cube array. The cube sampler selects the adjacent face when a filter tap crosses an edge or corner; do not offset one face's UV and clamp to [0, 1].
5. Compare each radial depth sample before averaging visibility. Convert filter radius from face texels to an angular footprint.
6. Keep every cube-array layer in DEPTH_STENCIL_READ_ONLY_OPTIMAL outside a face pass. The first-use barrier initializes all layers; each face render pass transitions its attachment to DEPTH_STENCIL_ATTACHMENT_OPTIMAL and back, with explicit fragment-read/depth-write dependencies.

## Failure modes addressed

- Face-local UV clamping duplicates edge texels and creates a visible seam. Direction-space taps cross into the neighboring face instead.
- Comparing perspective depth from independent 90-degree views creates different scales between faces. Radial depth uses one light-centred distance scale.
- A fixed up axis makes a tangent basis unstable near a pole. The reference axis switches before the cross product becomes degenerate.
- Averaging depth before comparing blockers can hide small occluders. Each sample is compared first, then the binary visibility values are weighted and averaged.
- Descriptor and image-layout disagreement can trigger validation errors or undefined sampling. The full cube array remains shader-readable between face passes, and render-pass dependencies synchronize sampling with depth writes.

## Automated coverage

rage_point_shadow_cubemap_tests checks all six face bases, face UV round-trips, shared-edge orientation, direction-space taps crossing +X into -Z, edge/corner/pole stability, radial-depth consistency and settings sanitization. Scene hierarchy tests also cover Point Light serialization, sanitized render extraction and world-space position propagation.

## Current limits and validation

- Four local Point Lights maximum, 512×512 per face in this first Vulkan tier.
- Point-light filtering currently uses manual Poisson PCF; point-light PCSS and quality tiers are not yet implemented.
- Spot Lights, shadow atlases and contact shadows remain planned.
- Source and CMake wiring are present, but a fresh Windows x64 CI build/CTest run is required after this integration.
- The implementation still needs visual validation on a physical Vulkan GPU. The validation scene should put casters across each of the twelve shared face edges and eight cube corners, then compare hard and filtered shadows at several ranges and resolutions. Do not mark the effect visually complete until those captures and Vulkan validation-layer checks pass.