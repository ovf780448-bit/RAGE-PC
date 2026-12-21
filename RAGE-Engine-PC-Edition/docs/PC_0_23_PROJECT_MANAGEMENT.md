# RAGE PC 0.23.0 — Project Management and Automatic Asset Indexing

## Project asset service

The project manager now owns the active project's asset database, filesystem watcher and background scan worker. It starts when a project is created or opened and stops watching the previous project when another project is opened.

- The watcher uses recursive Windows directory notifications on the project's \`Assets/\` directory. The internal \`.rage/\` cache is outside the watched tree.
- File notifications are coalesced behind a 650 ms quiet period. A burst of saves or a folder copy therefore produces one index refresh rather than a scan for every individual write.
- A dedicated worker recalculates the index, fingerprints and dependency graph, then atomically persists \`.rage/asset-database.json\`. The editor thread only publishes completed snapshots and renders the results.
- The watcher never imports models, mutates scene entities or calls ImGui from its worker thread.
- If the Windows notification buffer overflows, or an unexpected notification is received, a complete reconciliation scan is queued. The manual **SCAN ASSET DATABASE** control remains available when watching is unavailable.
- Switching projects invalidates pending results from the previous project. The worker operates on an isolated database snapshot, so it cannot mutate the newly opened project's in-memory index.

## Change tracking and reimport review

The database keeps UUID-style persistent IDs and FNV-1a 64-bit fingerprints. It detects added, modified, removed and unambiguously moved files, then rebuilds the model dependency graph using the existing dependency resolver.

After each successful refresh, the manager calculates the model files affected by the change set. This includes a model that changed directly and models that depend on a modified, moved, added or removed resource. The Content Browser presents these paths as **reimport candidates** so the user can review the impact before touching scene state.

Scene hot-reload is deliberately not performed by the filesystem thread. Replacing a model in a live scene must be a transactional editor operation that preserves entity identity, material overrides, hierarchy, selection and undo history. The current milestone provides automatic detection, indexing and a dependency-aware review queue without silently changing an in-progress scene.

## Validation

The Windows CI job builds the editor and all test targets, runs CTest and uploads the Windows x64 editor/shader artifact. The project-manager regression test creates a real OBJ/MTL/texture dependency chain, edits a texture externally, verifies automatic background indexing and checks that the dependent model is surfaced for reimport review. It also validates automatic handling of new and deleted files.

The watcher is specific to the current Windows 10/11 x64 target. Complete USD layer traversal and every application-specific FBX sidecar convention remain format-specific resolver work; this update does not claim otherwise.
