# RAGE PC Edition 0.4 — GPU Geometry and Directional Lighting

## Implemented

- Vertex format now includes position, albedo color and a face normal.
- Cube geometry uses 24 face-specific vertices so each face has a flat normal rather than smoothed corner normals.
- Temporary host-visible/coherent staging buffers feed device-local vertex and index buffers through one-time Vulkan command buffers.
- Temporary staging resources are released after the upload completes.
- Buffer allocation and binding failures now clean up partially created buffer resources.
- Graphics pipeline declares all three vertex attributes.
- Push constants contain model-view-projection and model matrices (128 bytes total).
- Vertex shader transforms normals into world space.
- Fragment shader adds ambient and Lambert-style directional diffuse lighting.
- Existing perspective camera and frame-rate-independent controls are retained.

## Automated validation

The Windows 2022 workflow installs the LunarG Vulkan SDK, configures CMake, compiles GLSL to SPIR-V, builds the C++ executable and packages the shaders beside it.

A successful CI run verifies compilation and packaging. It does not verify visual output on a physical GPU.

## Current limitations

- One rotating cube is rendered.
- Lighting is ambient plus directional diffuse; no specular BRDF, material maps, PBR workflow or shadow map yet.
- The cube's geometry is copied using device-local buffers. A general asset/mesh streaming system is not implemented.
- No scene hierarchy, editor panels, glTF loading, physics or atmospheric renderer yet.

## Next

Add validation layers/debug messenger, shadow mapping, PBR material data, scene abstractions and model import.
