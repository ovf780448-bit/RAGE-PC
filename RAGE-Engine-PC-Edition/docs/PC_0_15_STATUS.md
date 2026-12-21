# RAGE PC Edition 0.15 — Viewport and Gizmo Stability

## Bug fixes
- F-focus frames the selected object's world-space bounds, derived from geometry bounds and the complete world transform.
- Scroll deltas are clamped before exponential zoom; free-fly dolly uses a bounded rate and orbit zoom has explicit limits.
- Camera wheel navigation only activates over empty viewport space, not toolbar buttons or active widgets.
- Selected-object gizmo pivot uses the mesh bounds centre transformed by the entity's world matrix.
- Rotation and scale preserve that world-space pivot, so imported OBJ files with off-centre source origins no longer make the gizmo look detached.
- Selection-box edges are clipped against all six Vulkan homogeneous clip planes before perspective division; near-plane crossings no longer create displaced yellow outline segments.
- CMake project version updated to 0.15.0.

## Tests
- Added camera focus/zoom bounds regression tests, including non-finite and extreme radius inputs.
- Existing HDR decoder/IBL convolution and scene/import tests remain enabled in CTest.
- GitHub Actions run #257 completed successfully: Windows x64 editor/shader build, all CTest tests and package upload passed.
- The renderer compile failure from 0.14 was fixed by including the environment-map module header in VulkanContext.cpp.

## Known limits
- Interactive visual validation with multiple imported OBJ models, high-DPI displays and physical Vulkan GPUs is still required.
- CPU IBL convolution remains synchronous when an HDR environment is first loaded or replaced.
