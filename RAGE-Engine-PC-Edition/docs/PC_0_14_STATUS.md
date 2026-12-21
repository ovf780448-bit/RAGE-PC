# RAGE PC Edition 0.14 — HDR Image-Based Lighting

## Implemented
- Radiance RGBE HDR decoder for the common -Y/+X equirectangular orientation, with flipped axis variants, modern per-channel scanline RLE, flat pixels and legacy run-length encoding.
- Import limits: 16M source pixels, width up to 16384 and height up to 8192; malformed/truncated data returns a diagnostic instead of overrunning buffers.
- Equirectangular-to-cubemap conversion.
- Cosine-weighted diffuse irradiance convolution.
- GGX importance-sampled prefiltered specular cubemap and mip chain.
- Split-sum BRDF integration LUT.
- Vulkan cube-compatible images with mip/layer staging regions, explicit transfer-to-shader barriers and mip-aware samplers.
- PBR integration for diffuse irradiance, prefiltered reflection and BRDF LUT; Toon and Unlit modes remain independent.
- Content Browser → ENVIRONMENT imports an HDR file to Assets/Environment/default.hdr; the renderer detects timestamp changes and rebuilds IBL resources.
- Neutral default cubemaps and BRDF data ensure valid descriptor bindings when no environment is selected.

## Default quality profile
- Environment cubemap: 128x128 per face.
- Diffuse irradiance cubemap: 16x16 per face.
- Specular prefilter: 128x128 per face, 8 mip levels.
- BRDF LUT: 64x64.
- CPU convolution: 64 Hammersley samples per output texel.

## Known limits / next work
- CPU convolution and synchronous Vulkan upload currently pause the render loop when an HDR file is first selected or replaced.
- Environment rotation/intensity controls, skybox rendering and GPU compute convolution are not yet implemented.
- Material textures still use one mip and do not yet enable anisotropic filtering.
- Visual validation still requires a physical Vulkan PC and validation layers.
