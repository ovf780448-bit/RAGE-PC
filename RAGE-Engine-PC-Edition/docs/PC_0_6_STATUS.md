# RAGE PC Edition 0.6 — Workspace and viewport navigation

## Added in this milestone

- Viewport hover detection so camera controls do not consume keyboard input while the user edits other panels.
- Free-look camera with right mouse button and keyboard movement.
- Middle-mouse orbit around the active focus target.
- Shift + middle-mouse pan.
- Mouse-wheel zoom with clamped camera distance.
- F focuses the selected scene entity.
- Projection aspect ratio now follows the editor viewport rather than the whole application window.
- Dark purple editor theme retained.
- Workspace tabs inspired by the old mobile editor categories: Objects, Scripts, Scene, Lights, UI, Effects, Audio and Config.
- Content Browser categories for Textures, Models, Scripts and Presets; ADD opens the selected folder in Explorer.

## Controls

- W/A/S/D: move the scene camera.
- Q/E: move vertically down/up.
- Right mouse: look around.
- Middle mouse drag: orbit.
- Shift + middle mouse drag: pan.
- Mouse wheel: zoom.
- F: focus selected entity.
- Left Ctrl: move faster.
- Left Shift: descend slowly, unless used with middle mouse for panning.

## Important limitations

The Scripts, UI, Effects, Audio and Config tabs are organizational placeholders; the corresponding runtimes and tools are not implemented. The Content Browser indexes files and opens folders but does not yet import or process models, textures, materials or presets. Transform gizmos, drag-and-drop, undo/redo, PBR materials, shadow maps, sky atmosphere and volumetric clouds remain future systems.

## Atmosphere requirements for PC

The PC edition must not reproduce the mobile sky bugs. A clear daytime sky should be blue; overcast gray should come from cloud coverage and weather; and night exposure must become substantially darker. Fog density, cloud coverage, sun elevation and exposure must be independent controls.

The current renderer has no finished sky or atmosphere implementation. These are acceptance criteria for a future atmosphere milestone, not claims that this milestone already implements a sky.
