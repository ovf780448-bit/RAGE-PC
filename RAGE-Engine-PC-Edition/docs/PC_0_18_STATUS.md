# RAGE PC Edition 0.18 — Physical Atmosphere and Indirect Lighting

## Implemented

- CPU single-scattering atmosphere model with Rayleigh and Mie scattering.
- Exponential molecular/aerosol density, ozone absorption profile, spherical planetary boundary and solar disc.
- Input validation and bounded atmosphere map dimensions and integration sample budgets.
- Equirectangular floating-point HDR environment generation.
- Default startup environment now attempts to generate the physical sky and feed it through the existing environment/IBL convolution path.
- Vulkan fullscreen sky pipeline renders the environment cubemap as the HDR scene background before opaque meshes.
- Existing PBR IBL receives a multi-bounce diffuse visibility approximation and roughness/view-aware specular occlusion.
- Existing HDR import remains available and overrides the generated default when Assets/Environment/default.hdr is present.
- Added automated atmosphere generation and invalid-input tests.

## How the systems connect

1. The CPU atmosphere integrator produces linear HDR radiance over an equirectangular sky.
2. Existing IBL generation converts the sky to a cubemap, convolves diffuse irradiance, prefilters GGX specular mips and builds the BRDF integration LUT.
3. Vulkan uploads those resources.
4. The fullscreen sky pass samples the environment cubemap using the active camera ray.
5. Opaque PBR materials sample the same environment/IBL resources for their indirect diffuse and reflected specular response.
6. ACES tone mapping remains the final display transform.

## Explicit limitations

This is an initial physical-atmosphere implementation, not a complete production atmospheric renderer.

- Scattering is evaluated on the CPU at environment-generation time. It is not yet a dynamic GPU LUT solution.
- The model uses single scattering; multiple scattering and aerial perspective on geometry are not implemented.
- Moon/night cycle, weather coupling, volumetric fog and volumetric clouds are not integrated with this sky system.
- Global illumination remains image-based lighting plus a multi-bounce AO approximation. This is not dynamic SSGI, voxel GI or ray-traced GI.
- Reflections remain environment-cubemap reflections with GGX prefiltering. SSR, planar/local probes and ray-traced reflections are not implemented.
- There are no physical-GPU visual or performance results yet. Windows CI compilation and unit tests are necessary but do not guarantee visual correctness.

## Validation

- rage_atmosphere_tests checks map dimensions, finite/non-negative HDR output, blue-weighted daytime zenith, solar-disc directionality and rejection of invalid dimensions.
- Windows x64 Release CI also compiles both new sky shaders and the editor executable.
- Visual inspection, Vulkan validation-layer checks and GPU performance profiling remain required on a physical PC.
