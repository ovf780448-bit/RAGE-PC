# RAGE PC

RAGE PC Edition 0.24.0 is a Windows-first C++20 game-engine project.

## Source layout

- **`RAGE-Engine-PC-Edition/`**: canonical, extracted engine source. Make code changes here.
- **`Rage-Engine-PC-Edition-PC-0.22.zip`**: the original 0.22.0 source archive, retained as an immutable import snapshot.
- **`.github/scripts/patch_portable_import.py`**: deterministic source-hardening step applied when the original archive is imported.
- **`.github/workflows/prepare-source.yml`**: safe archive extraction, portable-import hardening, source publication, and the initial Windows build.
- **`.github/workflows/windows-ci.yml`**: regular Windows build and CTest validation for source changes.

## Windows build requirements

- Windows 10/11 x64
- Visual Studio 2022 with the Desktop development with C++ workload
- CMake 3.24 or newer
- Vulkan SDK 1.2 or newer, including `glslc`
- Network access for the first CMake configure, which fetches pinned dependencies

Open a Developer PowerShell in `RAGE-Engine-PC-Edition` and run:

```powershell
cmake --preset windows-x64-release
cmake --build --preset build-release --parallel 2
ctest --test-dir out/build/windows-x64-release -C Release --output-on-failure
```

The editor executable is produced at:

```
out/build/windows-x64-release/Release/RAGEEditor.exe
```

## Renderer update

The next graphics milestone is documented in the [RAGE PC 0.24 Renderer Revival roadmap](RAGE-Engine-PC-Edition/docs/PC_0_24_RENDERER_REVIVAL.md). It records the current Vulkan renderer baseline, distinguishes the desktop implementation from archived mobile references, and defines staged work for lighting, shadows, reflections and volumetric clouds.

## Photographic renderer benchmark

A self-contained reference project is available at [examples/PhotographicBenchmark](RAGE-Engine-PC-Edition/examples/PhotographicBenchmark/README.md). Open its `RAGEProject.json` in the editor to load the repeatable material/light test scene. It uses built-in meshes only and requires no third-party assets.

## Portable model import

The existing portable import path resolves local dependencies before staging a model package. It preserves paths relative to the selected asset root and validates the generated manifest.

Current explicit dependency handling includes:

- glTF JSON external buffers and images, percent-encoded paths, and embedded data URIs
- OBJ material-library references
- MTL texture directives, including common map options, quoted paths, and Windows backslash paths
- External material texture references exposed by Assimp for other supported formats

The package manifest records relative paths, file sizes, and FNV-1a 64-bit checksums. Checksums detect accidental changes; they are not cryptographic signatures. The resolver intentionally rejects missing files, absolute/remote URIs, symlinks, and paths escaping the selected asset root.

`AssetCooker::inspectPackage` reports all package drift in one pass: missing files, modified files and unlisted leftovers. The older `validatePackage` call remains available and uses the same inspection implementation.

The Content Browser now uses a versioned Asset Database with persistent UUID-style IDs, content fingerprints, unambiguous move detection and a resolver-backed dependency graph in `.rage/asset-database.json`. A recursive Windows file watcher feeds a debounced background indexing worker, so additions, edits, removals and renames update the index without a manual scan or an editor-frame stall. The manager also lists model assets affected by changed dependencies for safe reimport review. Version 1 indexes migrate to the current format.

See [the 0.23 project-management document](RAGE-Engine-PC-Edition/docs/PC_0_23_PROJECT_MANAGEMENT.md) and [the portable asset pipeline notes](RAGE-Engine-PC-Edition/docs/PC_0_22_PORTABLE_ASSETS.md). Complete USD layer traversal and every application-specific FBX sidecar convention are not claimed.

## CI

Windows CI configures the Release preset, compiles the editor and test targets, executes the complete CTest suite, and uploads the editor/shader artifacts. A green CI run validates compilation and automated tests; actual viewport/GPU behavior still requires a manual Windows runtime check.
