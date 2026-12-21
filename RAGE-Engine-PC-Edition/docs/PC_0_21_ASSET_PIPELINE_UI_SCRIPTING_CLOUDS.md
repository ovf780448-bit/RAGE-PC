# RAGE PC 0.21 — Asset Pipeline, UI, Lua and Volumetric Clouds

This milestone expands the 0.20 desktop editor foundations. It is intentionally scoped to systems which have code paths, persisted data and tests; a supported file extension does not imply every feature embedded in that file is already consumed by the renderer.

## 3D model and scene import

RAGE now uses Assimp 6.0.6 as its main scene/model importer. The Content Browser's 3D import dialog includes:

- glTF 2.0 and GLB 2.0
- FBX
- USD, USDA, USDC and USDZ (Assimp's TinyUSDZ importer)
- OBJ with MTL material references
- COLLADA / DAE
- X3D XML
- Other Assimp importers enabled by the upstream default importer set, including common interchange formats

Import creates an Empty model root and a hierarchy of source nodes, preserving local transforms. Each imported triangle mesh becomes an entity parented under its source node. Positions, normals, UV0, tangents/handedness, vertex colours, triangulated indices and basic PBR material values are converted to RAGE mesh/material data. Embedded textures are extracted into a sidecar folder beside the source asset. Each mesh stores both its source file path and source-mesh index; scene serialization versions 8 and 9 reload mesh data from the original file after a project is reopened. Version 9 stores absolute model, material texture and script references relative to the scene file using an explicit `@scene/` path marker, so moving the complete project folder does not preserve stale machine-specific absolute paths.

### VRML and X3D scope

Assimp's VRML importer in this version invokes a separate MeshLab clone-and-patch step at configure time, which failed in the Windows CI environment. The build therefore disables that optional Assimp path while keeping Assimp's independent X3D importer enabled.

RAGE supplies a built-in ASCII VRML97 / X3D Classic reader for IndexedFaceSet coordinate arrays and polygon index lists in `.wrl`, `.vrml` and `.x3dv` inputs. It triangulates polygon fans, generates averaged vertex normals and reconstructs those meshes when a saved scene is reopened. This is a useful geometry importer, not a complete VRML scene-graph implementation: arbitrary VRML nodes, sensors, scripts, interpolators, texture transforms and all primitive-node semantics are not fully imported. X3D XML is handled through Assimp; the `.x3dv` Classic encoding also uses the built-in IndexedFaceSet reader.

### Import boundaries

The renderer currently consumes static triangle meshes. Assimp can parse skeletons, bones, skin weights and animation tracks from some source formats, but RAGE's current mesh vertex layout and animation player do not yet apply skeletal skinning or imported animation clips. FBX rigging/animation is therefore not advertised as runtime-ready yet. The importer also retains the original model path for reloading and external dependencies; it does not yet package every external MTL, image, USD layer or glTF buffer into a self-contained project copy. Move/copy the source and its sidecars together, or keep it at its existing location.

## Volumetric clouds

The old environment-map-only sky composition is extended with a procedural volume ray marcher in `shaders/sky.frag`. For each sky pixel it intersects a cloud altitude slab, evaluates a 3D density field from multiple value-noise scales, shapes the cloud vertical profile, applies coverage thresholding and high-frequency erosion, then integrates extinction and radiance along the camera ray. Additional samples in the sun direction estimate internal self-shadowing; silver-lining and ambient terms provide a forward-lit edge and softer fill. The cloud result composites over the existing HDR environment and uses the scene directional light.

Cloud quality presets change the view-ray and light-ray budgets. The Clouds workspace exposes coverage, density, base altitude, layer thickness, wind speed/direction, detail scale, silver lining and ambient fill. Parameters are sanitized before being sent through Vulkan push constants and are persisted per project in `Config/EditorSettings.json`.

This is a real procedural 3D density volume, not a flat sky photograph or a cubemap painted with cloud pixels. It is still a screen-space ray-marched cloud layer, not a complete weather simulation: there is no 3D weather-map texture, multiple cloud layers, cloud casting into the scene's shadow map, cloud history reprojection, precipitation or volumetric fog integration yet. The sample presets are designed as realtime budgets; visual quality and frame time require testing on the target GPU.

## UI canvas and visual designer

The UI data model supports Panel, Text, Button, Image, ProgressBar, Checkbox and Slider elements. Elements have a validated Panel-only parent hierarchy, 9-point anchors, reference resolution, position/size, text and asset path, foreground/background colours, font size, corner radius, opacity, visibility/enabled state and value/min/max settings. Hit testing accepts the interactive element types.

The editor's UI Designer provides:
- an element hierarchy;
- create controls for all seven element types;
- a 1920×1080 scaled canvas preview;
- selection and an inspector for anchors, transform, colours, text, opacity, corner radius, font size and values;
- save/load to `Assets/UI/Main.rageui.json`.

The editor workspace now enables ImGui docking and exposes persistent, resizable/dockable scene, hierarchy, inspector and content-browser windows, with File/Edit/Project/Window/Help menus.

The UI canvas is currently a persisted design document and editor preview. A standalone game-runtime UI renderer, font atlas/text shaping, packaged image rendering and event dispatch to gameplay scripts are separate follow-up work; the preview should not be mistaken for a complete in-game UI runtime.

## Lua scripting

Lua 5.4 is compiled as a static runtime and is attached to entities through a serialized Script component. A separate Lua state is created per scripted entity. Supported lifecycle functions are:
- `on_create()`
- `on_update(dt)`
- `on_destroy()`

The initial RAGE Lua API includes `rage.log`, `rage.delta_time()`, `rage.math.clamp()`, scene lookup by name/ID, and entity name/position/rotation/scale/visibility get/set/translate operations. Entities with a Rigidbody component also expose velocity get/set and impulse application. The editor can create a starter `.lua` file, assign an existing script into the project, open it in the built-in text editor, save, reload, enable/disable and show runtime errors. Files are watched for timestamp changes and reloaded on change.

The runtime removes Lua's `io`, `os`, `package`, `debug`, `coroutine`, `dofile`, `loadfile`, `load`, `require` and garbage-collector control globals. Callbacks are instruction-budgeted and each VM is memory-budgeted to 16 MiB. This is a constrained embedded scripting environment, not a formally security-audited sandbox. Rigidbody velocity and impulse plus basic scene lookup are exposed. Input, audio, raycasts, collision callbacks and a general event bus are not yet exposed as script APIs.

## Automated tests

The Windows x64 CTest suite now includes:
- OBJ, glTF 2.0, GLB 2.0, VRML97 and X3D Classic import followed by RAGE scene save/reload;
- cloud settings range/default/quality sanitization;
- Lua entity lifecycle, transformation API, enable/disable and restricted library checks;
- the existing scene, primitive, render graph, atmosphere, IBL, camera, shadow and engine foundation tests.

A successful CMake configure is not a passing build. The latest workflow must complete compilation, CTest and artifact upload before this milestone is treated as CI-validated. Visual cloud quality, UI interaction on a running window, USDZ/FBX sample compatibility and GPU performance still require manual Windows/GPU testing.

## Scene portability update in 0.22

RAGE 0.22 writes new `.ragescene` documents as format version 9. Model source paths, material texture paths and script paths that were absolute at save time are serialized as `@scene/<relative-path>`. The loader resolves only this explicit marker against the new scene directory. Unmarked paths preserve their existing behavior, and scene formats v1–v8 remain accepted.

The Windows model importer test creates an OBJ/MTL/texture project, saves it, verifies the explicit path markers, converts a copy to legacy v8 with absolute references, then moves the v9 project directory and verifies that both geometry and the base-color texture resolve from the relocated project.
