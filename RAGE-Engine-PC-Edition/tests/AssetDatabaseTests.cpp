#include "assets/AssetDatabase.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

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
} // namespace

int main() {
  namespace fs = std::filesystem;
  const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = fs::temp_directory_path() /
                    ("rage_asset_database_tests_" + std::to_string(suffix));
  const auto assets = root / "Assets";
  const auto databaseFile = root / ".rage" / "asset-database.json";

  try {
    writeText(assets / "Models" / "robot.obj", "model-v1");
    writeText(assets / "Textures" / "albedo.png", "texture-v1");

    rage::AssetDatabase database;
    std::vector<rage::AssetDatabaseChange> changes;
    std::string error;
    require(database.refresh(assets, changes, &error),
            "Initial asset scan failed: " + error);
    require(database.entries().size() == 2U, "Initial scan must index both assets.");
    require(changes.size() == 2U &&
            countKind(changes, rage::AssetDatabaseChangeKind::Added) == 2U,
            "Initial scan must report both files as added.");

    require(database.save(databaseFile, &error),
            "Persisting the first asset database failed: " + error);

    rage::AssetDatabase restored;
    require(restored.load(databaseFile, &error),
            "Loading the persisted asset database failed: " + error);
    require(restored.entries().size() == 2U,
            "Restored asset database must contain both indexed files.");

    require(restored.refresh(assets, changes, &error),
            "Unchanged asset scan failed: " + error);
    require(changes.empty(), "An unchanged project must not report changes.");

    writeText(assets / "Textures" / "albedo.png", "texture-v2");
    fs::remove(assets / "Models" / "robot.obj");
    writeText(assets / "Scripts" / "rotate.lua", "return true");

    require(restored.refresh(assets, changes, &error),
            "Changed asset scan failed: " + error);
    require(countKind(changes, rage::AssetDatabaseChangeKind::Added) == 1U,
            "New script must be classified as added.");
    require(countKind(changes, rage::AssetDatabaseChangeKind::Modified) == 1U,
            "Edited texture must be classified as modified.");
    require(countKind(changes, rage::AssetDatabaseChangeKind::Removed) == 1U,
            "Deleted model must be classified as removed.");

    require(restored.save(databaseFile, &error),
            "Saving refreshed asset database failed: " + error);
    rage::AssetDatabase secondRestore;
    require(secondRestore.load(databaseFile, &error),
            "Reloading refreshed asset database failed: " + error);
    require(secondRestore.entries().size() == 2U,
            "Refreshed database must contain only the remaining assets.");

    // A malformed cache must not destroy the last valid in-memory snapshot.
    const auto invalidDatabaseFile = root / ".rage" / "invalid-database.json";
    writeText(invalidDatabaseFile, "{ not valid JSON");
    require(!secondRestore.load(invalidDatabaseFile, &error),
            "Malformed asset database JSON must be rejected.");
    require(!error.empty(), "Malformed cache rejection must provide a diagnostic.");
    require(secondRestore.entries().size() == 2U,
            "Failed database loading must preserve the previous snapshot.");

    // Case-sensitive filesystems can represent a collision that Windows
    // itself cannot create. On Windows, use an invalid root to verify that a
    // failed scan still preserves the last known-good snapshot.
#if !defined(_WIN32)
    writeText(assets / "Scripts" / "ROTATE.lua", "case-collision");
    require(!secondRestore.refresh(assets, changes, &error),
            "Case-colliding paths must be rejected for the Windows target.");
#else
    require(!secondRestore.refresh(root / "MissingAssets", changes, &error),
            "A missing asset root must be rejected.");
#endif
    require(!error.empty(), "Failed scan must provide a diagnostic.");
    require(secondRestore.entries().size() == 2U,
            "A failed scan must preserve the previous database snapshot.");
    require(changes.empty(), "A failed scan must not return partial change events.");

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
