# RAGE PC Edition 0.12 — Layered PBR Materials

## Implemented in source

- Extended the material component with clearcoat, clearcoat roughness, wetness and dust response.
- Added a separate dielectric GGX clearcoat specular lobe to the forward PBR fragment shader.
- Wetness smoothly lowers the base surface roughness with a floor; dust raises roughness and applies a restrained dust tint.
- Added Inspector controls for all four values.
- Extended the C++ draw uniform and both GLSL draw-data blocks together, preserving the Vulkan std140 layout.
- Scene serialization now writes format version 6 and reads versions 1–5 with safe defaults for the new properties.
- Added a scene round-trip test for the new material fields.
- Preserved the existing 0.11 HDR, ACES, manual exposure, Render Graph and CSM implementation.

## Not yet implemented

- GPU loading and sampling for base-color, tangent-space normal, metallic-roughness, AO and emissive textures.
- Tangent generation and UV support for imported meshes; the current importer is OBJ geometry only.
- HDR environment-map import, irradiance convolution, prefiltered specular maps and BRDF integration LUT (IBL).
- Point/spot lights, local-light shadow atlas, cascade blending, screen-space reflections and GI.

## Validation

GitHub Actions Windows x64 build was triggered by the 0.12 commits. The latest check observed during this update was still installing the Vulkan SDK; shader compilation, C++ build, CTest and artifact upload had not completed at that point. Visual validation still requires running the editor on a physical Vulkan PC.
