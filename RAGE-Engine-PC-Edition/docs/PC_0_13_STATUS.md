# RAGE PC Edition 0.13 — Texture Mapping and Tangent Space

## Implemented in source
- Mesh vertices carry UV coordinates and a tangent vector with bitangent handedness.
- OBJ import supports vt and face position/UV/normal references, including positive and negative indices.
- Tangent frames are calculated per triangle; missing or degenerate UVs receive a stable orthogonal fallback.
- Vulkan mesh input consumes position, color, normal, UV and tangent.
- Windows Imaging Component decodes PNG, JPEG, BMP and TIFF into RGBA with dimension and memory bounds.
- Vulkan uploads texture data through a staging buffer, explicit image barriers, sampled image views and repeat samplers.
- Texture cache distinguishes SRGB color data from linear data.
- Forward PBR samples base-color, tangent-space normal, metallic-roughness (G=roughness, B=metallic), AO (R) and emissive maps.
- Missing/invalid paths use initialized neutral textures.
- Descriptor layout/pool reserves five material-map samplers in addition to the directional shadow map.
- Scene format v6 and the 0.12 clearcoat/wetness/dust properties are preserved.

## Next work
- Generate mip chains and enable anisotropic filtering after device capability checks.
- Add a texture import browser and material preview in the editor.
- Add HDR environment-map import, irradiance convolution, prefiltered specular mips and a BRDF integration LUT (IBL).
- Add glTF 2.0 import/material extraction, then FBX support.
- Move first-use texture decoding/upload to an asynchronous upload queue.

## Validation
- Windows x64 build, GLSL compilation and CTest are triggered by the branch update.
- OBJ UV/tangent regression test checks UV orientation and normalized tangent generation.
- Physical Vulkan-PC testing is still required for image orientation, normal-map conventions, memory use and frame-time impact.
