# RAGE PC Edition 0.16 — Viewport, Camera and CSM Stability

## Fixes for the supplied screenshots

### 1. Detached yellow selection bounds and transform gizmo
- The engine previously rendered the ImGui editor/gizmo using the camera state from the previous frame, then updated the camera inside `drawFrame()` before drawing the 3D scene.
- Camera input now runs after `ImGui::NewFrame()` and before `EditorLayer::render()`. The gizmo, yellow bounds and scene therefore use the same camera transform in the same frame.
- The pre-render viewport-input check uses the last known viewport rectangle and the current pointer, excluding the toolbar strip and active ImGui controls.

### 2. Extreme zoom/crop in the central viewport
- The scene HDR image is allocated at full swapchain resolution, while the scene itself is drawn only inside the editor viewport rectangle.
- The fullscreen ACES pass previously sampled UV 0..1 across the whole HDR image while drawing only inside the smaller viewport. This stretched the full frame into that rectangle.
- The tone-map push constants now carry the viewport's normalized offset and size, and the fragment shader samples only that corresponding HDR sub-rectangle.
- Orbit zoom now tracks the current selection's bounding radius, or the combined visible-scene bounds when no object is selected. The minimum orbit distance is kept outside the target bounds.

## Dossier-driven graphics work

The supplied technical dossier recommends a scalable CSM baseline before optional ray tracing, with split distribution, transition blending and editor diagnostics (pages 10–11 and 21–22). This release implements a focused subset:
- Four directional cascades.
- Hybrid uniform/logarithmic split distribution (`Split Lambda`).
- Overlapping cascade frusta so the shader can cross-fade between valid maps.
- Fade of the farthest cascade at `Shadow Distance`.
- Editor controls for distance, split lambda, blend width, depth bias and texel-scaled normal bias.
- Optional cascade-color visualization for debugging; global render settings remain available when no object is selected.

## Tests and validation

- Added `rage_shadow_cascade_settings` to verify uniform/logarithmic splits, monotonic ranges, overlap coverage and parameter clamping.
- Expanded camera zoom tests for larger selection bounds.
- Existing scene, render-graph, HDR/IBL, camera and foundation tests remain registered.
- CMake project version is `0.16.0`.

## Known limits

- This package was edited from the supplied PC source ZIP. The local execution environment does not provide the Windows/Vulkan SDK toolchain or a physical Vulkan GPU, so a native Windows x64 build, shader compilation and visual runtime validation must still be run on a Windows machine/CI.
- The release does not claim that every visual limitation in the dossier is solved. Automatic exposure, HDR display output, RTGI, SSR, probe baking, volumetric atmosphere/cloud rendering, weather simulation, local-light shadow atlases, contact shadows, temporal AA and GPU profiling remain future milestones.
- Four 2048² shadow layers increase shadow-map memory and render cost compared with the previous three-cascade baseline; profile on more than one GPU tier before raising quality defaults.
