# RAGE PC 0.22.1 — Portable Assets and Pipeline Reliability

## Starting point

RAGE PC 0.21 already contains the Assimp-based model import pipeline documented in
`PC_0_21_ASSET_PIPELINE_UI_SCRIPTING_CLOUDS.md`. This milestone does not reimplement
FBX, glTF/GLB, USD, OBJ, DAE, X3D or the built-in VRML97 reader.

## 0.22.0 implementation slice

### Portable asset directory packages

- Copy an entire asset directory while preserving its relative directory layout.
- Reject unsafe destination paths and source/destination overlap.
- Reject symbolic links instead of following paths outside the package.
- Generate `rage-assets.manifest.json` only after all package files have been copied.
- Record each relative path, byte size and FNV-1a 64-bit checksum.
- Validate package manifests, reject duplicate or traversal paths, and detect missing, truncated or modified files.
- Keep the existing single-file cooker API intact.

- Expose structured validation findings through \`AssetPackageValidationReport\`.
- Classify package drift into missing files, modified files and unlisted leftovers without stopping at the first file-level issue.
- Keep \`validatePackage\` as a backwards-compatible boolean API, implemented through the new inspection path.
- Verify the diagnostics with a regression test that edits, removes and adds package files, then confirms that re-cooking clears the drift.


The checksum is intended to detect accidental changes or corruption. FNV-1a is not a cryptographic authenticity or tamper-proofing mechanism.

`AssetCooker::inspectPackage` returns all file-level findings in one report. The `valid` flag is false whenever the manifest cannot be read, a listed file is missing or changed, or an unlisted file remains in the package. This diagnostic API is the foundation for future editor reimport prompts and Asset Database change tracking.

### Diagnostic logging integration

- Compile the existing thread-safe Logger into `rage_core`.
- Add a dedicated CTest target for file creation, severity filtering and concurrent writers.
- Use runtime checks rather than `assert`, so tests remain active in Release builds.

### CI and handoff

- Run the Windows x64 workflow for pushes to the 0.22 feature branch family as well as main.
- Keep the existing Vulkan shader compilation, editor build, complete CTest run and build artifact upload.
- A successful CI run validates compilation and automated tests. Manual Windows/GPU testing is still required for viewport rendering and editor workflows.

## Follow-up work

1. Resolve and package external dependencies discovered during model import, including glTF URI resources, OBJ/MTL references and common texture sidecars.
2. Make imported asset references project-relative rather than dependent on absolute paths from the source computer.
3. Add import reports with missing-resource diagnostics and reimport/change detection.
4. Add an asset database and deterministic cooking for runtime builds.

These follow-ups must preserve backward compatibility with existing `.ragescene` files and keep the current importer behavior intact.

## Model dependency resolver

The resolver scans supported dependency declarations before packaging a model:

- glTF JSON `buffers[].uri` and `images[].uri`, including percent-decoded relative paths. Embedded `data:` URIs are intentionally skipped.
- OBJ `mtllib` references.
- MTL texture directives such as `map_Kd`, `map_Ks`, `map_Ke`, `map_Bump`, `bump`, `norm`, `disp`, `decal` and `refl`, including common map options and quoted paths.
- External material texture paths exposed by Assimp for other supported model formats.

`AssetDependencyResolver::cookModel` stages only the model and discovered project-local dependencies, then uses the existing package cooker to create a manifest. The original project tree is not modified.

The resolver rejects missing dependencies, absolute or remote URIs, symbolic links and path traversal outside the configured asset root. It does not claim complete USD layer traversal or every application-specific FBX sidecar convention. Those formats require dedicated dependency adapters before they can be considered fully portable.

The dedicated `rage_model_asset_dependency_resolution` CTest verifies glTF buffer/image discovery, percent-encoded paths, OBJ-to-MTL-to-texture chains, package validation, missing-resource failure and traversal rejection.

## Project-relative scene references

- New scene saves use serialization version 9.
- Absolute model, material texture and script paths are stored as explicit `@scene/` paths relative to the scene file.
- Version 9 loading resolves only the explicit marker, avoiding reinterpretation of older unmarked relative paths.
- Version 1–8 compatibility remains in place.
- The model importer test verifies that a project containing an OBJ, MTL and texture can be moved to a different directory and reopened, and that a legacy v8 scene with absolute paths still loads.

## Content Browser import workflow

The Models tab now resolves a selected model before importing it into the scene. A dependency preview lists each discovered local file and its role. If the selected model's dependencies live above or outside its containing folder, the user can choose a broader source root and resolve again.

The **Package + Import** action stages the model and discovered files, cooks them into a unique directory under `Assets/Models`, validates the generated manifest through the existing cooker, and imports the packaged model path into the active scene. On scene-import failure, the newly created package directory is removed so a broken import does not leave an orphaned asset folder.


## Project Asset Database — persistent identity and dependency graph

- Every indexed asset receives a UUID v4-style persistent ID. IDs survive normal content edits and save/load cycles.
- A unique rename or move preserves the previous ID when exactly one removed entry and one new entry have the same extension, size and content fingerprint. Ambiguous byte-identical files deliberately do not inherit IDs.
- The database builds dependency edges from supported model files to discovered buffers, material libraries and textures using the existing `AssetDependencyResolver`.
- Dependency edges store source and target asset IDs, not fragile file paths. The current UI reports the number of indexed assets, change events, dependency links and unresolved dependency warnings.
- Model dependency failures are kept as diagnostics and do not discard the rest of the file index.
- The version 2 JSON cache is stored outside `Assets/` at `.rage/asset-database.json`. Version 1 caches are still loadable and receive persistent IDs during migration.

The current resolver-backed dependency scan covers `.3ds`, `.abc`, `.blend`, `.dae`, `.fbx`, `.glb`, `.gltf`, `.obj`, `.ply`, `.stl`, `.usd`, `.usdz`, `.wrl` and `.x3d` model extensions. Actual relationships depend on what the resolver can discover inside each format.

This milestone still uses manual scans. Continuous filesystem watching, stable metadata across ambiguous duplicate-content moves, full format-specific sidecar traversal and automatic reimport are follow-up work.
