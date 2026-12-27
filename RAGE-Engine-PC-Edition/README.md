# RAGE Engine — PC Edition 0.21 (Asset Pipeline, Lua, UI Designer and Volumetric Clouds)

RAGE is an independent native Windows game-engine project inspired by the ambition of large open-world rendering technology. Its PC runtime and editor are being designed around C++20 and Vulkan. The goal is a scalable high-realism renderer, not a mobile renderer stretched to a desktop window.

## Current editor foundation

- Native Windows 10/11 x64 application using C++20, CMake, GLFW and Vulkan 1.2+.
- Dear ImGui editor with a dark purple theme.
- Workspace tabs for Objects, Scripts, Scene, Lights, UI, Effects, Audio and Config.
- Entity component model: Transform, optional Mesh Renderer, PBR-ready Material, Camera, Directional Light and Rigid Body components.
- Drag-and-drop parent/child hierarchy with cycle prevention and world-transform preservation on reparent.
- Recursive world transforms for rendering, selection outlines, picking and camera focus.
- Inspector controls for entity identity, local transform, visibility and component properties, including base color, metallic, roughness, AO, emissive and texture references.
- Content Browser categories for Textures, Models, Scripts, Presets and HDR Environment maps.
- HDR Environment import copies a selected Radiance .hdr/.rgbe file to Assets/Environment/default.hdr; the renderer detects file changes and rebuilds IBL maps.
- Viewport zoom clamps mouse/trackpad spikes; camera F-focus frames the selected mesh's transformed bounds. Orbit distance is constrained by the current selected mesh or whole-scene bounds.
- Camera input is updated before the editor draws selection bounds and gizmos, so camera motion and overlay projection use the same frame matrix. Wheel input is disabled over the toolbar and active ImGui widgets.
- Manipulator pivots use the mesh bounds centre; rotate/scale preserve that centre for imported meshes with off-centre source origins.
- Selection-box edges are clipped in Vulkan homogeneous clip space before perspective division to prevent detached yellow segments near camera clipping planes.
- Versioned .ragescene scene save/load (format v12, including Point Lights, dynamic sky palette, latitude/longitude-based solar cycle, atmospheric conditions, layered materials, Rigid Body data and scene-relative asset references; formats v1–v11 remain supported).
- Data-driven Render Graph that validates resource dependencies and schedules frame passes.
- Per-entity, per-frame Vulkan uniform descriptors for material and lighting data.
- Per-material shading selection: direct-lit PBR, three-band Toon and Unlit.
- Layered PBR controls: clearcoat GGX lobe, clearcoat roughness, wetness-driven roughness response and dust tint/roughness response; values are stored in scene format v9.
- OBJ import reads vt UVs and position/UV/normal face references, supports positive and negative indices, and generates tangent/bitangent handedness per triangle.
- Vulkan mesh vertices carry UV and tangent data; imported meshes and the editor cube expose five vertex attributes.
- Windows min/max macros are disabled before GLFW/Vulkan headers to keep standard-library `std::min` / `std::max` calls compatible with MSVC.
- Windows Imaging Component decodes PNG/JPEG/BMP/TIFF to RGBA, uploads GPU textures through staging buffers and explicit image-layout barriers, and caches SRGB/linear variants.
- Per-material base-color, tangent-space normal, metallic-roughness, ambient-occlusion and emissive maps are bound to the forward shader. Missing/invalid paths use valid neutral defaults instead of uninitialized descriptors.
- Radiance RGBE HDR import with bounded dimensions and support for modern per-channel RLE and flat/legacy scanlines.
- CPU-generated environment cubemap, cosine-weighted diffuse irradiance cubemap, GGX-prefiltered specular cubemap mip chain and split-sum BRDF integration LUT.
- Vulkan uploads create cube-compatible layered images and a 2D BRDF LUT with explicit staging copies, image-layout barriers and mip-aware samplers.
- PBR combines direct Cook-Torrance lighting with split-sum diffuse/specular image-based lighting; startup now attempts to generate a physical Rayleigh/Mie sky and derive IBL from it, with a neutral fallback if generation/upload fails.
- Base-color and emissive maps use SRGB; normal, metallic-roughness and AO maps use linear UNORM data.
- Scene directional-light data and a bounded list of up to four local Point Lights are passed to the draw pipeline.
- Per-swapchain-image floating-point HDR color targets (`R16G16B16A16_SFLOAT`, with an `R32G32B32A32_SFLOAT` fallback).
- Separate HDR scene and presentation render passes; the HDR scene is sampled by a fullscreen ACES fitted tone-mapping pass.
- Four stabilized Cascaded Shadow Maps (CSM) rendered into a 2048×2048-per-cascade depth texture array, with configurable log/linear split distribution, overlapping cascade transitions, final-distance fade and manual 3×3 PCF for PBR and Toon.
- Local Point Lights: up to four per scene, with serialized color/intensity/range and per-light shadow controls exposed in the Inspector.
- Each shadow-casting Point Light renders six 90-degree depth faces into a 512×512 cube-array slot. Radial depth is shared across all faces; direction-space Poisson PCF uses samplerCubeArray so taps crossing an edge or corner select the neighboring face instead of clamping local face UVs.
- Point-light direct illumination is integrated into PBR and Toon with inverse-square distance attenuation and a bounded range fade. The point-shadow cube array uses explicit image-layout transitions and render-pass read/write dependencies.
- Per-material cast-shadow data is kept in the scene; the CSM baseline currently uses the active scene directional light.
- Global HDR exposure slider (−5 to +5 EV) in Inspector → Render Settings, applied before ACES without changing material values. Tone mapping samples the scene viewport sub-rectangle of the full-resolution HDR target rather than stretching the whole editor frame into the central viewport.
- Camera-frustum culling for opaque geometry; the shadow pass still considers off-camera objects so they can cast into the view.
- Editor UI is composited after tone mapping so ImGui colors are not tone-mapped with the 3D scene.
- Free-fly, orbit, pan, focus and wheel-zoom camera navigation.
- Runtime foundations: monotonic FrameClock/Delta Time, keyboard/mouse/gamepad input sampling, binary ResourceManager cache, worker JobSystem, and a CPU profiler.
- Gameplay foundations: sphere-based rigid-body physics with gravity, ground collision and raycasts; transform keyframe animation; A* navigation graph; guarded native C++ script callbacks.
- Production foundations: UDP socket transport, WAV playback baseline, localization catalog/fallback, input-frame replay data, standalone generic ECS registry, UI canvas/hit testing, safe asset-copy cooker and Windows crash minidumps.
- Scene rendering is clipped to the editor viewport's actual framebuffer rectangle; fullscreen tone-map sampling uses the same normalized viewport rectangle.
- Procedural 3D ground grid and colored world axes (X red, Y green, Z blue).
- Click-to-select picking against transformed instances of the current unit-cube mesh, including object rotation and scale.
- Selected-object bounds outline and interactive Move / Rotate / Scale axis and XY/XZ/YZ plane handles.
- World and Local transform spaces; snapping controls for translation, rotation and scale.
- Ctrl+Z / Ctrl+Y scene history for gizmo transforms, Inspector edits, entity creation/deletion and OBJ imports.
- Native Windows OBJ import, GPU mesh buffers, triangle-accurate viewport picking and scene reload.

## Viewport controls

Camera wheel input is bounded; scrolling over the viewport toolbar or an active widget does not zoom the scene.

- **W / A / S / D:** free-fly forward, left, backward and right while the pointer is over the Scene Viewport.
- **E / Q:** fly vertically up / down.
- **Hold right mouse button + move mouse:** look around in free-fly mode; release right mouse to return the cursor.
- **Middle mouse drag:** orbit around the current focus point.
- **Shift + middle mouse drag:** pan the camera and focus point together.
- **Mouse wheel:** zoom toward or away from the focus point; while right mouse is held, it dollies the free camera.
- **F:** frame the selected mesh using its transformed bounds centre and size (including parent transforms).
- **Left Shift:** accelerate free-fly movement (3×) when the middle mouse button is not held.
- **Left Ctrl:** precision movement (0.25×) when the middle mouse button is not held.
- Keyboard flight is enabled while the Scene Viewport is hovered; click the viewport before using WASD.

## Selection, transform tools and model import

- Click a visible mesh in the viewport to select it; click empty space to clear selection.
- **MOVE / ROTATE / SCALE** choose the active transform tool.
- Drag red X, green Y or blue Z axis handles, or the XY/XZ/YZ plane handles.
- **WORLD / LOCAL** switches gizmo orientation between global axes and the selected object's rotation basis.
- Enable **SNAP** to quantize translation, rotation or scale using the visible step value.
- The Inspector remains synchronized with the selected entity's transform.
- **Ctrl+Z / Ctrl+Y:** undo / redo gizmo edits, Inspector edits, entity create/delete and OBJ import operations.
- **Material → Shading Model:** choose PBR, TOON or UNLIT for each mesh.
- In Content Browser → MODELS, import supported formats through Assimp 6.0.6: OBJ, FBX, glTF 2.0, GLB 2.0, USD/USDA/USDC/USDZ, COLLADA/DAE and X3D XML, plus the built-in VRML97 / X3D Classic geometry reader.
- Model import creates a root entity and preserves source-node hierarchy and local transforms. Imported mesh entities retain the source model path and mesh index so scene reload can reconstruct their geometry.
- Mesh conversion currently includes positions, normals, UV0, tangents/handedness, vertex colours, triangle indices and basic PBR material factors. Embedded textures are extracted to a sidecar folder next to the source model.
- Scene serialization format v12 stores Point Light components, imported model references, material/texture references and sky atmosphere/solar location settings with explicit scene-relative path markers; versions v1–v11 remain readable.

The 0.21 importer is designed around static triangle meshes. Skeletal skinning and imported animation clips are not yet consumed by the runtime. External sidecar files, glTF buffers/images and USD layers are not yet fully repackaged into a self-contained project; keep source files and their dependencies together. See `docs/PC_0_21_ASSET_PIPELINE_UI_SCRIPTING_CLOUDS.md` for the precise implemented scope and limitations.

## Build requirements

Windows 10/11 x64, Visual Studio 2022 with Desktop C++, CMake 3.24+, Vulkan SDK 1.2+ and a Vulkan-capable GPU driver. Internet access on first configure fetches GLFW, GLM, Dear ImGui and nlohmann/json.

    cmake --preset windows-x64-release
    cmake --build --preset build-release
    .\out\build\windows-x64-release\Release\RAGEEditor.exe

Keep the generated shaders folder beside RAGEEditor.exe.

## Dynamic sky and atmosphere

The visible zenith supports a six-stop sRGB palette (`#4179AF`, `#93B4D7`, `#89CFF0`, `#87CEEB`, `#AEC6D2`, `#8DA4BC`) with a pale `#DFECF7` horizon edge. The solar cycle uses NOAA's equation-of-time, solar declination and hour-angle approximation, with project latitude/longitude and the computer's local UTC offset. Sunrise, sunset, dawn and twilight therefore shift with season and geography. Altitude thins the apparent atmosphere, while relative humidity modulates aerosol haze. Lua exposes `rage.sky`, including daily local-time color schedules. See [SKY_ATMOSPHERE_SCRIPTING.md](docs/SKY_ATMOSPHERE_SCRIPTING.md).

## Development roadmap

1. **Scene/components foundation:** Transform, Mesh Renderer, Camera, Directional Light and Point Light components; parent/child transforms and versioned scene serialization.
2. **Asset pipeline:** extend OBJ with FBX, glTF 2.0, texture and material import, caching and safe error reporting.
3. **Render Graph and shading:** floating-point HDR, ACES tone mapping, manual EV exposure, frustum culling and four blended CSM cascades are implemented. Next: Spot Lights and their shadows, contact shadows, outlines, transparency, compute effects and automatic exposure.
4. **Lighting and post-processing:** split-sum IBL plus half-resolution Vulkan SSR and one-bounce SSGI are implemented. SSR uses a min/max Hi-Z depth hierarchy, bounded hierarchical traversal, binary hit refinement, roughness/confidence rejection and environment-IBL fallback. SSGI uses deterministic screen-space surface gathering, approximate segment visibility and camera-reprojected temporal accumulation with depth/normal rejection. Both effects are reconstructed to full resolution with depth/normal bilateral upsampling. Next: robust motion-vector-aware history for animated geometry, temporal SSR filtering, probe/voxel GI, local reflection probes, bloom, depth of field, temporal exposure and color grading.
5. **Atmosphere and weather:** 0.18 adds a CPU-generated single-scattering Rayleigh/Mie sky used as the default visible background and IBL source. Dynamic GPU scattering LUTs, night/moon cycle, aerial perspective, fog controls, weather and volumetric clouds remain planned.
6. **Open-world runtime:** world-cell streaming, asynchronous asset residency, physics/vehicle simulation, AI crowds/traffic, missions, inventory and persistence.

## Honest implementation status

The current forward Vulkan path consumes per-entity material and directional-light data. PBR combines direct Cook-Torrance/GGX lighting with split-sum IBL (diffuse irradiance, prefiltered GGX specular and a BRDF LUT). RAGE PC 0.18 adds a single-scattering Rayleigh/Mie atmosphere generated as an equirectangular HDR image, converted through the existing IBL path and rendered with a fullscreen Vulkan sky pass. RAGE PC 0.19 adds a three-target G-buffer (HDR scene, world normal/roughness, albedo/metallic), sampled depth, independent half-resolution Vulkan SSR/SSGI targets, frame UBOs, descriptor sets and dedicated graphics pipelines. A per-swapchain min/max Hi-Z pyramid is built from scene depth and consumed by hierarchical SSR traversal; candidate hits are refined at full resolution, then a signed reflection delta replaces the environment-specular estimate where confidence is sufficient. The environment cubemap remains the fallback for off-screen misses and rough surfaces. SSGI gathers deterministic Vogel-disk surface samples, reconstructs world positions/normals, rejects invalid hemispheres and approximate occlusion, then estimates one diffuse bounce. Its history is reprojected through the previous view-projection and rejected on depth/normal disagreement; the inspector exposes history weight. A final depth/normal bilateral upsample reconstructs both half-resolution effects at viewport resolution before ACES. These are real raster screen-space lighting passes, but they are not complete scene-wide GI: hidden/off-screen geometry is unavailable, and moving-object history is not yet driven by a dedicated motion-vector buffer. No hardware ray-tracing extension, acceleration structure or RTX-class GPU is required. Toon uses three hard diffuse bands, and Unlit bypasses direct lighting. The 0.16 renderer uses four overlapped CSM cascades with configurable blend and debug coloring. The frame draws camera-frustum-culled opaque geometry into floating-point HDR/G-buffer targets, evaluates screen-space passes, composites the editor viewport sub-rectangle with ACES and EV exposure, then draws the editor overlay. The 0.12 material slice added a layered clearcoat BRDF lobe and scalar wetness/dust response. The 0.13 slice added OBJ UV/tangent data and five GPU material-map bindings. The 0.14 slice added Radiance HDR import and CPU-convolved environment, irradiance, prefiltered specular and BRDF resources. The Render Graph still does not own a general transient-resource allocator or automatic Vulkan barrier compiler.

Material maps are loaded at first use through Windows Imaging Component and uploaded to Vulkan as one-mip sampled images. Missing/unsupported paths fall back to white albedo/MR/AO/emissive maps and a flat normal map. Material-map mip generation, anisotropic filtering and material texture hot-reload remain future work. Environment IBL uses a Radiance HDR file at Assets/Environment/default.hdr; the editor imports one through Content Browser → ENVIRONMENT → IMPORT HDR. The default CPU convolution profile is 128px environment/specular, 16px irradiance, 8 prefilter mips and a 64px BRDF LUT. HDR decoding is bounded to 16M source pixels. The current CSM implementation uses four camera-frustum cascades with texel-snapped light matrices, overlapping transition coverage, configurable split distribution, 3×3 PCF and optional cascade-color debugging. Exposure is manually controlled in EV; automatic/temporal exposure is not implemented. Spot Lights and shadows, contact shadows, motion-vector-aware temporal SSGI for animated geometry, temporal SSR filtering, voxel/probe GI, planar/local reflection probes, bloom, depth of field, outlines, transparency, dynamic atmosphere controls, weather and volumetric clouds remain future work. The OBJ importer reads positions, UVs and normals and generates triangle tangents; FBX, glTF and MTL extraction are not implemented. The component and parent/child scene foundation remains independent of visual style. Runtime subsystem scope is intentionally foundational: PhysicsWorld currently supports sphere bodies, a ground plane and raycasts; animation is transform keyframes; AI navigation is an explicit node graph with A*; scripts support sandboxed Lua callbacks and internal native C++ callbacks (C# and visual-graph VMs are not yet shipped); audio is single-channel Windows WAV playback; networking is UDP transport only; UI canvas data and hit-testing are not yet rendered by the runtime UI pipeline. The generic ECS registry is available alongside, not yet replacing, the existing scene/hierarchy storage. AssetCooker currently copies and validates files rather than converting/compressing formats. Input replay records frames but is not yet wired to deterministic whole-engine playback. Crash dumps are local Windows minidumps; there is no telemetry upload.

The mobile Phase 4.2 graphics archive is a reference for porting the atmosphere/cloud subsystem. It is not the complete old mobile editor and its Android/OpenGL ES runtime is not reused as the PC renderer.

## Rendering principles

- Clear daytime sky must be blue; gray overcast must be driven by actual cloud/weather state rather than an accidental global fog effect.
- Night exposure must become genuinely dark.
- Fog, cloud coverage, sun elevation and exposure must be independent controls.
- The default renderer must not require hardware ray tracing. Advanced GPU features can be optional quality tiers.
- Each milestone must pass a Windows build; visual quality must also be checked in a real Vulkan runtime on PC hardware.

## RAGE PC 0.19 — screen-space reflections and one-bounce GI

- Added a three-attachment opaque G-buffer: linear HDR scene radiance, world-space normal/roughness and albedo/metallic, plus a sampled depth attachment.
- Added per-swapchain half-resolution SSR and SSGI color targets, frame UBOs, descriptor sets, samplers, framebuffers and independent Vulkan pipelines, plus a per-mip min/max Hi-Z depth pyramid.
- SSR reconstructs world positions, traverses the min/max Hi-Z hierarchy, refines candidate intersections at full depth resolution, rejects low-confidence/rough hits and writes a signed delta that replaces the prefiltered environment-specular estimate where a reliable screen hit exists.
- SSGI gathers deterministic Vogel-disk screen samples, reconstructs source positions and normals, tests approximate segment visibility and estimates a single diffuse bounce.
- SSGI temporally reprojects the previous result through the previous camera matrix and validates history using previous depth and world normals. The inspector exposes independent enable, distance/radius, thickness, strength and SSGI history-weight controls.
- The implementation is raster/depth based and does not require Vulkan ray-tracing extensions, acceleration structures or an RT-capable GPU. Environment IBL remains the reflection fallback.
- Limits: screen-space effects only see surfaces present in the current G-buffer. SSR does not yet have its own temporal filter; SSGI history uses camera reprojection with depth/normal rejection but has no dedicated object motion-vector buffer, so fast-moving geometry can still ghost. SSGI is one-bounce screen-space GI, not complete scene-wide GI; voxel/probe GI and off-screen indirect lighting remain future work.

## RAGE PC 0.18 — physical atmosphere and indirect lighting

- Added a validated Rayleigh/Mie single-scattering atmosphere model with exponential density profiles, ozone absorption, planetary ground intersection and solar disc.
- Generates a linear HDR equirectangular sky and derives the environment cubemap, diffuse irradiance, GGX specular mips and BRDF LUT through the existing IBL convolution.
- Added a fullscreen Vulkan sky pass that displays the active environment cubemap in the editor viewport before opaque geometry.
- Added multi-bounce diffuse visibility and roughness/view-aware specular occlusion approximations in the PBR IBL shader.
- Existing HDR environment import still overrides the generated default sky.
- No GPU multi-scattering LUT, aerial perspective, SSGI, voxel GI, SSR, planar probes or ray-traced reflections are included in this slice. Physical-GPU visual/performance validation remains required.

## RAGE PC 0.16 — graphics stability slice

- Fixed the one-frame camera/overlay ordering issue that could detach the yellow selection bounds and transform gizmo while orbiting, panning or zooming.
- Camera zoom now uses the live selection radius, or the aggregate visible-scene bounds when nothing is selected, to avoid diving through large geometry.
- Fixed HDR tone-map UVs for the editor's central viewport, preventing the extreme crop/zoom artifact shown in the supplied screenshot.
- Expanded directional CSM to four cascades with overlapping transition coverage, configurable split lambda, shadow distance, blend width, slope depth bias and texel-scaled normal bias controls.
- Added an optional cascade-color debug view in Inspector → Render Settings; global render settings remain accessible even with no selected object.
- Automated tests cover camera bounds, cascade split distribution and cascade overlap math. Physical-GPU visual validation is still required.


## RAGE PC 0.21 — Asset Pipeline, UI, Scripts and Volumetric Clouds

- Multi-format static scene/mesh import through Assimp 6.0.6: glTF/GLB, FBX, USD-family, OBJ/MTL, DAE and X3D XML; a built-in ASCII VRML97/X3D Classic IndexedFaceSet path is included.
- Dockable desktop editor workspace with File/Edit/Project/Window/Help menus.
- Persisted 2D UI canvas with a visual hierarchy/inspector designer and interactive preview mode.
- Per-entity Lua 5.4 behaviours with lifecycle callbacks, entity transform API, hot reload, instruction and memory budgets.
- Procedural 3D volumetric cloud ray marching over the HDR sky, with self-shadowing and per-project controls.

See [PC 0.21 implementation notes](docs/PC_0_21_ASSET_PIPELINE_UI_SCRIPTING_CLOUDS.md) for supported features and importer/runtime limitations.


## Portable asset packaging (0.22)

The 0.22 asset dependency resolver can discover project-local glTF JSON buffer and image URIs, OBJ material-library references, MTL texture map references, and external texture paths exposed by Assimp materials. It can package the source model and discovered files while preserving their paths relative to the configured project asset root. Data URIs and embedded model textures remain inside their source files and are not copied as separate dependencies.

The resolver rejects missing files, remote or absolute URIs, symbolic links, and references that escape the configured asset root. This avoids silently producing incomplete packages or copying files from arbitrary locations. USD layer composition, arbitrary FBX sidecar conventions, and dependencies hidden in unsupported application-specific metadata are not claimed as fully resolved in this initial slice. Run the package manifest validator after transfer to detect missing or accidentally modified files.

## Portable scene references (0.22)

New `.ragescene` files use serialization version 11. Absolute model, material texture and script paths are stored with an explicit `@scene/` prefix and a path relative to the scene file. Sky palette, horizon color and atmospheric conditions are saved with the scene. When the project folder is moved, the loader resolves these references against the new scene location. Existing scene files from versions 1–10 remain readable with their original path behavior and default atmosphere settings.

## Content Browser model packaging (0.22)

The Models tab now previews the model's local dependencies before import. Users can change the source root when sidecar files live in a parent folder, then package the model and all discovered dependencies into a unique folder under `Assets/Models`. The active scene imports the project-local packaged model path rather than keeping a link to the original download location.
