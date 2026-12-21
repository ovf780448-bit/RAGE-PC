# RAGE PC Edition 0.3 — First 3D Scene

## Implemented

- GLM-based perspective projection and view transforms using Vulkan's zero-to-one depth range.
- Free-look camera with WASD movement, Q/E vertical movement and right-mouse look.
- Delta-time-based movement so control speed is not tied to frame rate.
- Indexed cube mesh with per-vertex color.
- Vulkan vertex and index buffers for the starter geometry.
- Per-swapchain-image depth images, device-local depth memory, image views and depth testing.
- Depth attachments are recreated together with swapchain framebuffers after resize.
- A model transform animates the cube so the scene visibly changes over time.
- SPIR-V shaders loaded relative to the executable directory.

## Controls

- W / A / S / D: move.
- Q / E: down / up.
- Hold right mouse: look around.
- Left Shift: descend slowly.

## Automated validation

The Windows workflow installs the LunarG Vulkan SDK, configures the Visual Studio 2022 x64 preset, compiles the GLSL shaders, builds the C++ engine and uploads the executable with its adjacent shader directory.

CI success validates compilation, linking and package creation. It does not prove runtime rendering on a physical GPU; that still requires a Windows PC with a working Vulkan driver.

## Next renderer work

- Vulkan validation layers and debug messenger.
- Device-local geometry buffers with staging uploads.
- Normal vectors, lighting and a basic PBR material pipeline.
- Camera/input polish and a reusable scene/mesh abstraction.

## Current limitations

- One rotating cube is rendered; this is not yet a full scene editor.
- No material textures, physically based lighting, shadows, imported meshes, scene hierarchy, physics or cloud system yet.
- Initial vertex/index buffers are host-visible for simplicity; the optimization pass should migrate them to device-local memory.
