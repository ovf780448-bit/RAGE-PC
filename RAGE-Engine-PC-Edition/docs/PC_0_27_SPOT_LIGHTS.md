# RAGE PC 0.27 — Spot Lights

## Component

A Spot Light is attached to any scene entity through **Add Component → Spot Light**. The light's forward axis is local **-Z**. Its world-space direction includes the entity's parent transforms, so the usual Transform rotation controls the aim.

The Inspector exposes color, luminous intensity, maximum range, inner cone angle and outer cone angle. The inner angle controls the fully illuminated centre of the beam. The outer angle marks the beam boundary. A smooth interpolation between their cosine values softens the edge. The renderer clamps invalid values and keeps a minimum half-degree gap between the two angles.

## Rendering

The scene can contain up to four visible Spot Lights, independently of the four Point Lights. The current forward Vulkan renderer applies inverse-square distance attenuation, a smooth range fade and a smooth cone falloff. Both PBR and Toon materials receive spot illumination; Unlit materials intentionally ignore direct lights.

This first slice does not provide Spot Light shadows. Directional cascaded shadows and seam-aware point-light cubemap shadows remain separate systems.

## Scene compatibility

Scene format version 13 serializes Spot Light color, intensity, range and cone angles. The loader continues to accept versions 1–12 with their original defaults. Component edits participate in the existing scene snapshot undo/redo history.

## Validation

The scene hierarchy integration test covers serialization, parent-composed world position, transformed local -Z direction, and conversion of cone angles to the cosine values consumed by the shader. Windows x64 CI compiles the GLSL/Vulkan path and runs the full CTest suite. CI does not replace visual inspection or frame-time measurement on physical Vulkan hardware.
