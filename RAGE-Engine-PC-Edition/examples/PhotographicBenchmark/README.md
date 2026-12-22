# RAGE Photographic Benchmark

A small, reproducible reference project for evaluating the RAGE PC 0.24 Vulkan renderer.

## Open it

1. Build and launch RAGE PC 0.24.
2. In the Project Manager choose **Open Project**.
3. Select this folder's `RAGEProject.json`.
4. Open the Render settings/Inspector to switch between Performance, Balanced and High IBL quality.
5. Keep exposure at 0 EV for the baseline capture. Use the same viewport size and camera framing for before/after comparisons.

## Scene contents

- Weathered concrete ground and a wet limestone deck.
- A reflective pool-surface proxy for clearcoat/specular/IBL testing.
- A material sample row: powder plaster, glazed ceramic, brushed steel, polished chrome, oxidized copper and matte rubber.
- Brushed aluminum cylinder, clearcoat copper torus, painted-steel panel and exposed concrete props.
- Emissive cyan calibration marker.
- Warm directional sun with shadows and a reference camera marker.
- Blue point-light pool accent, up to two six-face Point Light shadow maps, and a warm Spot Light material key with a 1024px local shadow map to exercise attenuation, cone falloff and shadow reception.

All geometry uses RAGE built-in primitives. No downloaded models, texture packs or HDRI are required, so the project has no external asset-license dependencies.

## Important limits

The blue pool surface is deliberately a material/IBL reflection proxy. It does **not** implement water transmission, refraction, animated waves, shoreline foam or underwater absorption. Those belong to the later water milestone.

The scene uses the procedural Rayleigh/Mie atmosphere by default. To compare real photographic environment lighting, place a licensed Radiance `.hdr` or `.rgbe` panorama in `Assets/Environment`, then select it under the editor's Render settings. Keep the same panorama and IBL profile across captures.

## Benchmark protocol

Capture the scene at the same window size and camera position for each build. Record:

- Median and 95th-percentile frame time after a 10-second warm-up.
- IBL profile, shadow profile, cloud quality and viewport resolution.
- Whether close-up normals, distant mip levels, roughness transitions and metal reflections remain stable.
- Any cloud shimmer, shadow acne/peter-panning, SSR ghosting or exposure clipping.

A CI pass proves scene loading/serialization and shader compilation; it does not prove visual quality or real GPU performance. Use a real supported Vulkan GPU for performance and validation-layer captures.
