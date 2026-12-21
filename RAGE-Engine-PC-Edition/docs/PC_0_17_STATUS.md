# RAGE PC Edition 0.17 — Cloud Asset Foundation

## Scope of this incremental update

This update starts the desktop port of the Phase 4.2 atmosphere/cloud reference. It does not claim that volumetric clouds are already rendered by Vulkan.

### Implemented in this slice

- Added `RawNoiseTexture3D`, a bounded raw-data loader for 3D noise textures.
- Validates non-zero dimensions and 1–4 channels.
- Checks multiplication overflow before calculating the required byte count.
- Enforces a configurable memory budget before allocation.
- Requires the file size to match the declared texture layout exactly.
- Detects missing files and incomplete reads with actionable exceptions.
- Added automated tests for valid RGBA data, invalid dimensions, mismatched file size and memory-budget rejection.
- Preserved the Phase 4.2 reference sources and exact noise payloads under `references/phase4.2-clouds/`.

## Reference payload layout

The reference archive documents these inputs:

- Base noise: 128 × 128 × 128, RGBA8.
- Detail noise: 64 × 64 × 64, RGBA8.
- Blue noise: 64 × 64, single channel.

The loader is a CPU-side validation boundary only. Vulkan image creation, staging uploads, descriptor bindings, ray marching, temporal accumulation, cloud shadows and weather integration remain future implementation work.

## Next implementation sequence

1. Add Vulkan 3D image allocation and staging upload with explicit format/extent checks.
2. Bind base/detail/blue-noise resources through a dedicated atmosphere descriptor set.
3. Port the Phase 4.2 density profile and Beer–Lambert ray-marching model to desktop GLSL.
4. Add stable light integration and cloud self-shadowing.
5. Add temporal reprojection/accumulation with camera-cut and weather-change rejection.
6. Expose coverage, density, altitude, wind, quality and performance controls in the editor.

## Validation status

The Windows x64 CI workflow builds the editor and runs all registered CTest targets. A successful CI run verifies compilation and automated tests; it does not replace visual validation on a physical Vulkan GPU.
