#include "assets/AssetDatabase.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool condition, const std::string& message) {
  if (!condition) throw std::runtime_error(message);
}

void writeText(const std::filesystem::path& path, const std::string& contents) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!output) throw std::runtime_error("Could not create test asset: " + path.string());
  output << contents;
  if (!output) throw std::runtime_error("Could not write test asset: " + path.string());
}

std::size_t countKind(const std::vector<rage::AssetDatabaseChange>& changes,
                      rage::AssetDatabaseChangeKind kind) {
  std::size_t count = 0;
  for (const auto& change : changes) {
    if (change.kind == kind) ++count;
  }
  return count;
}

const rage::AssetDatabaseEntry* findEntry(
    const rage::AssetDatabase& database,
    const std::filesystem::path& path) {
  for (const auto& entry : database.entries()) {
    if (entry.relativePath.lexically_normal() == path.lexically_normal()) return &entry;
  }
  return nullptr;
}

bool hasDependency(const rage::AssetDatabase& database,
                   const std::string& sourceId,
                   const std::string& targetId,
                   const std::string& kind) {
  for (const auto& dependency : database.dependencies()) {
    if (dependency.sourceAssetId == sourceId &&
        dependency.targetAssetId == targetId &&
        dependency.kind == kind) return true;
  }
  return false;
}
} // namespace

int main() {
  namespace fs = std::filesystem;
  const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = fs::temp_directory_path() /
                    ("rage_asset_database_tests_" + std::to_string(suffix));
  const auto assets = root / "Assets";
  const auto databaseFile = root / ".rage" / "asset-database.json";

  try {
    // A real OBJ -> MTL -> texture chain is used to validate persisted GUIDs
    // and dependency edges rather than testing only synthetic JSON records.
    writeText(assets / "Models" / "robot.obj",
      "mtllib robot.mtl\n"
      "v 0 0 0\n"
      "v 1 0 0\n"
      "v 0 1 0\n"
      "f 1 2 3\n");
    writeText(assets / "Models" / "robot.mtl",
      "newmtl Robot\n"
      "Kd 1 1 1\n"
      "map_Kd ../Textures/albedo.png\n");
    writeText(assets / "Textures" / "albedo.png", "texture-v1");
    writeText(assets / "Presets" / "unused.json", "{\"preset\":true}");

    rage::AssetDatabase database;
    std::vector<rage::AssetDatabaseChange> changes;
    std::string error;
    require(database.refresh(assets, changes, &error),
            "Initial asset scan failed: " + error);
    require(database.entries().size() == 4U, "Initial scan must index all four assets.");
    require(changes.size() == 4U &&
            countKind(changes, rage::AssetDatabaseChangeKind::Added) == 4U,
            "Initial scan must report every file as added.");

    const auto* originalModel = findEntry(database, "Models/robot.obj");
    const auto* originalMaterial = findEntry(database, "Models/robot.mtl");
    const auto* originalTexture = findEntry(database, "Textures/albedo.png");
    require(originalModel && originalMaterial && originalTexture,
            "Model, material and texture must be indexed.");
    const std::string modelId = originalModel->id;
    const std::string materialId = originalMaterial->id;
    const std::string textureId = originalTexture->id;
    require(modelId.size() == 36U && materialId.size() == 36U &&
            textureId.size() == 36U && modelId != materialId &&
            modelId != textureId && materialId != textureId,
            "Every asset must receive a unique UUID-shaped persistent ID.");

    require(database.dependencies().size() == 2U,
            "Model dependency graph must include material and texture edges.");
    require(hasDependency(database, modelId, materialId, "material-library"),
            "Model must link to its material library by persistent ID.");
    require(hasDependency(database, modelId, textureId, "texture"),
            "Model must link to its texture by persistent ID.");
    const auto directTextureDependents = database.dependentsOf(textureId, false);
    const auto recursiveTextureDependents = database.dependentsOf(textureId, true);
    require(directTextureDependents.size() == 1U &&
            directTextureDependents.front() == modelId,
            "Direct dependent lookup must return the model that uses the texture.");
    require(recursiveTextureDependents.size() == 1U &&
            recursiveTextureDependents.front() == modelId,
            "Recursive dependent lookup must include the texture's model.");
    require(database.dependencyIssues().empty(),
            "A complete OBJ/MTL/texture chain must not produce dependency warnings.");

    require(database.save(databaseFile, &error),
            "Persisting the first asset database failed: " + error);

    rage::AssetDatabase restored;
    require(restored.load(databaseFile, &error),
            "Loading the persisted asset database failed: " + error);
    require(restored.entries().size() == 4U,
            "Restored asset database must contain all indexed files.");
    require(restored.dependencies().size() == 2U,
            "Restored asset database must retain dependency edges.");

    require(restored.refresh(assets, changes, &error),
            "Unchanged asset scan failed: " + error);
    require(changes.empty(), "An unchanged project must not report changes.");
    require(findEntry(restored, "Models/robot.obj")->id == modelId,
            "Persistent asset IDs must survive save, load and unchanged scans.");

    // A unique byte-identical rename preserves its ID and produces a move event.
    fs::rename(assets / "Models" / "robot.obj",
               assets / "Models" / "robot-renamed.obj");
    require(restored.refresh(assets, changes, &error),
            "Renamed asset scan failed: " + error);
    require(countKind(changes, rage::AssetDatabaseChangeKind::Moved) == 1U,
            "A unique rename must be reported as moved.");
    require(countKind(changes, rage::AssetDatabaseChangeKind::Added) == 0U &&
            countKind(changes, rage::AssetDatabaseChangeKind::Removed) == 0U,
            "A uniquely identified rename must not become an add/remove pair.");
    const auto* movedModel = findEntry(restored, "Models/robot-renamed.obj");
    require(movedModel && movedModel->id == modelId,
            "A uniquely renamed asset must retain its persistent ID.");
    require(hasDependency(restored, modelId, materialId, "material-library") &&
            hasDependency(restored, modelId, textureId, "texture"),
            "Dependency edges must continue to target the same IDs after a rename.");

    // Same-size content edits must still be detected. Independent added and
    // removed files exercise the other two change classes without breaking
    // the model's dependency chain.
    writeText(assets / "Textures" / "albedo.png", "texture-v2");
    fs::remove(assets / "Presets" / "unused.json");
    writeText(assets / "Scripts" / "rotate.lua", "return true");

    require(restored.refresh(assets, changes, &error),
            "Changed asset scan failed: " + error);
    require(countKind(changes, rage::AssetDatabaseChangeKind::Added) == 1U,
            "New script must be classified as added.");
    require(countKind(changes, rage::AssetDatabaseChangeKind::Modified) == 1U,
            "Same-size edited texture must be classified as modified.");
    require(countKind(changes, rage::AssetDatabaseChangeKind::Removed) == 1U,
            "Deleted preset must be classified as removed.");
    require(findEntry(restored, "Models/robot-renamed.obj")->id == modelId,
            "Unmodified assets must retain their IDs after unrelated changes.");
    require(findEntry(restored, "Textures/albedo.png")->id == textureId,
            "Modified assets must retain their IDs.");
    require(hasDependency(restored, modelId, textureId, "texture"),
            "Content edits must not break dependency links to persistent IDs.");

    require(restored.save(databaseFile, &error),
            "Saving refreshed asset database failed: " + error);
    rage::AssetDatabase secondRestore;
    require(secondRestore.load(databaseFile, &error),
            "Reloading refreshed asset database failed: " + error);
    require(secondRestore.entries().size() == 4U,
            "Refreshed database must contain only the remaining assets.");
    require(secondRestore.dependencies().size() == 2U,
            "Reloading must retain the refreshed dependency graph.");

    // A malformed cache must not destroy the last valid in-memory snapshot.
    const auto invalidDatabaseFile = root / ".rage" / "invalid-database.json";
    writeText(invalidDatabaseFile, "{ not valid JSON");
    require(!secondRestore.load(invalidDatabaseFile, &error),
            "Malformed asset database JSON must be rejected.");
    require(!error.empty(), "Malformed cache rejection must provide a diagnostic.");
    require(secondRestore.entries().size() == 4U,
            "Failed database loading must preserve the previous snapshot.");

    // The first database format remains loadable and receives IDs during migration.
    const auto legacyDatabaseFile = root / ".rage" / "legacy-database.json";
    writeText(legacyDatabaseFile,
      "{\"format\":\"RAGE Asset Database\",\"version\":1,\"hash\":\"FNV-1a-64\","
      "\"assets\":[{\"path\":\"Legacy/data.bin\",\"extension\":\".bin\","
      "\"sizeBytes\":4,\"fnv1a64\":\"0123456789abcdef\"}]}");
    rage::AssetDatabase legacy;
    require(legacy.load(legacyDatabaseFile, &error),
            "Version 1 asset database must migrate: " + error);
    require(legacy.entries().size() == 1U &&
            legacy.entries().front().id.size() == 36U,
            "Migrated legacy assets must receive persistent IDs.");
    require(legacy.save(legacyDatabaseFile, &error),
            "Migrated asset database must save in the current format: " + error);
    rage::AssetDatabase migrated;
    require(migrated.load(legacyDatabaseFile, &error),
            "Migrated version 2 asset database must load: " + error);
    require(migrated.entries().front().id == legacy.entries().front().id,
            "Migrated IDs must remain stable after saving and reloading.");

    // Failed scans preserve the last known-good snapshot on every platform.
#if !defined(_WIN32)
    writeText(assets / "Scripts" / "ROTATE.lua", "case-collision");
    require(!secondRestore.refresh(assets, changes, &error),
            "Case-colliding paths must be rejected for the Windows target.");
#else
    require(!secondRestore.refresh(root / "MissingAssets", changes, &error),
            "A missing asset root must be rejected.");
#endif
    require(!error.empty(), "Failed scan must provide a diagnostic.");
    require(secondRestore.entries().size() == 4U,
            "A failed scan must preserve the previous database snapshot.");
    require(changes.empty(), "A failed scan must not return partial change events.");

    // Identical duplicate contents are ambiguous: do not guess which old ID
    // belongs to a replacement file when both previous candidates match.
    const auto ambiguousAssets = root / "AmbiguousAssets";
    writeText(ambiguousAssets / "A" / "copy.bin", "same-content");
    writeText(ambiguousAssets / "B" / "copy.bin", "same-content");
    rage::AssetDatabase ambiguous;
    require(ambiguous.refresh(ambiguousAssets, changes, &error),
            "Initial ambiguous asset scan failed: " + error);
    const std::string firstDuplicateId = ambiguous.entries()[0].id;
    const std::string secondDuplicateId = ambiguous.entries()[1].id;
    require(firstDuplicateId != secondDuplicateId,
            "Duplicate-content assets must still have distinct IDs.");
    fs::remove_all(ambiguousAssets / "A");
    fs::remove_all(ambiguousAssets / "B");
    writeText(ambiguousAssets / "C" / "copy.bin", "same-content");
    require(ambiguous.refresh(ambiguousAssets, changes, &error),
            "Ambiguous replacement scan failed: " + error);
    require(countKind(changes, rage::AssetDatabaseChangeKind::Added) == 1U &&
            countKind(changes, rage::AssetDatabaseChangeKind::Removed) == 2U &&
            countKind(changes, rage::AssetDatabaseChangeKind::Moved) == 0U,
            "Ambiguous duplicate content must be reported as add/remove, not a guessed move.");
    require(ambiguous.entries().front().id != firstDuplicateId &&
            ambiguous.entries().front().id != secondDuplicateId,
            "Ambiguous replacement must receive a fresh persistent ID.");

    std::error_code ignored;
    fs::remove_all(root, ignored);
    std::cout << "RAGE asset database tests passed.\n";
    return 0;
  } catch (const std::exception& exception) {
    std::error_code ignored;
    fs::remove_all(root, ignored);
    std::cerr << "RAGE asset database test failed: " << exception.what() << '\n';
    return 1;
  }
}
