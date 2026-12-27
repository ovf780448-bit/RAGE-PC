# Play Mode

RAGE's in-editor Play Mode runs the current scene without turning runtime changes into authored project data.

## Controls

- **Play** in the main toolbar starts a runtime session.
- **Stop** ends the session and restores the scene captured when Play was pressed.
- **F5** starts or stops Play Mode.
- **Esc** stops Play Mode while it is running. In Edit Mode, Esc keeps its existing application-close behavior.

## Runtime behavior

Physics simulation and Lua component lifecycle/update callbacks run only while Play Mode is active. Opening a project or editing a scene does not advance rigid bodies or execute gameplay scripts.

At Play entry, RAGE captures a SceneSnapshot. The snapshot includes entity IDs and allocation state, hierarchy, transforms, components, rigid-body values, shared mesh references, and sky settings. The editor also snapshots its UI Canvas and selection, UI scale, audio preview volume, exposure, shadow, screen-space and volumetric-cloud settings. During Play, scripts and physics can move entities, spawn or destroy entities, and change scene data; editor panels can be used for temporary inspection and tuning.

When Stop is requested, RAGE first resets the script runtime so Lua on_destroy callbacks can still access the temporary runtime scene. It then destroys transient physics bodies and restores both the captured scene and editor-owned settings. The next Play session synchronizes scripts again, so Lua states and per-session timers start fresh.

## Edit data protection

Scene Save, Save All, Reload Scene, Project Manager navigation, UI Canvas save, project-settings save, and Ctrl+S are disabled or blocked while Play Mode is active. Closing the application during Play restores the edit snapshot before the normal project save path runs.

Runtime changes are intentionally discarded on Stop and are not added to the authored Undo/Redo history. Changes made to external Lua source files remain file changes and are not rolled back by the scene snapshot.

## Current scope

This first Play Mode iteration runs physics and Lua gameplay behaviors inside the editor viewport. The editor panels remain available for inspection and temporary runtime tweaking. Standalone game launch, runtime camera selection, and a dedicated game-only viewport are separate follow-up work.
