#include "assets/AssetProjectManager.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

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

template <typename Predicate>
bool waitFor(rage::AssetProjectManager& manager, Predicate predicate,
             std::chrono::milliseconds timeout = std::chrono::seconds(8)) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < deadline) {
    manager.tick();
    if (predicate()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
  }
  manager.tick();
  return predicate();
}

bool hasChange(const rage::AssetProjectManager& manager,
               rage::AssetDatabaseChangeKind kind,
               const std::filesystem::path& path) {
  for (const auto& change : manager.changes()) {
    if (change.kind == kind &&
        change.relativePath.lexically_normal() == path.lexically_normal()) return true;
  }
  return false;
}

} // namespace

int main() {
  namespace fs = std::filesystem;
  const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = fs::temp_directory_path() /
                    ("rage_asset_project_manager_tests_" + std::to_string(suffix));
  const auto assets = root / "Assets";
  const auto model = assets / "Models" / "robot.obj";
  const auto material = assets / "Models" / "robot.mtl";
  const auto texture = assets / "Textures" / "albedo.png";

  try {
    writeText(model,
      "mtllib robot.mtl\n"
      "v 0 0 0\n"
      "v 1 0 0\n"
      "v 0 1 0\n"
      "f 1 2 3\n");
    writeText(material,
      "newmtl Robot\n"
      "Kd 1 1 1\n"
      "map_Kd ../Textures/albedo.png\n");
    writeText(texture, "texture-v1");

    rage::AssetProjectManager manager;
    std::string error;
    require(manager.openProject(root, &error),
            "Opening the project asset manager failed: " + error);
    require(manager.isWatching(),
            "The project Assets directory must be monitored while the project is open.");

    require(waitFor(manager, [&] {
      return !manager.isScanning() && manager.database().entries().size() == 3U;
    }), "The initial background asset scan did not finish.");

    require(manager.database().dependencies().size() == 2U,
            "The initial background scan must build the model dependency graph.");

    const auto* initialTexture = [&]() -> const rage::AssetDatabaseEntry* {
      for (const auto& entry : manager.database().entries()) {
        if (entry.relativePath == fs::path("Textures/albedo.png")) return &entry;
      }
      return nullptr;
    }();
    require(initialTexture != nullptr, "The texture must be present in the initial index.");
    const std::string initialFingerprint = initialTexture->fnv1a64;

    // An external edit is detected without pressing the manual scan button.
    writeText(texture, "texture-v2");
    require(waitFor(manager, [&] {
      const auto* updated = [&]() -> const rage::AssetDatabaseEntry* {
        for (const auto& entry : manager.database().entries()) {
          if (entry.relativePath == fs::path("Textures/albedo.png")) return &entry;
        }
        return nullptr;
      }();
      return !manager.isScanning() && updated &&
             updated->fnv1a64 != initialFingerprint &&
             hasChange(manager, rage::AssetDatabaseChangeKind::Modified,
                       "Textures/albedo.png");
    }), "A modified asset must be indexed automatically after the debounce window.");

    require(manager.affectedModelPaths().size() == 1U &&
            manager.affectedModelPaths().front() == fs::path("Models/robot.obj"),
            "Changing a texture must identify the model that depends on it.");

    writeText(assets / "Scripts" / "rotate.lua", "return true");
    require(waitFor(manager, [&] {
      return !manager.isScanning() &&
             manager.database().entries().size() == 4U &&
             hasChange(manager, rage::AssetDatabaseChangeKind::Added,
                       "Scripts/rotate.lua");
    }), "A newly created project asset must be indexed automatically.");

    fs::remove(assets / "Scripts" / "rotate.lua");
    require(waitFor(manager, [&] {
      return !manager.isScanning() &&
             manager.database().entries().size() == 3U &&
             hasChange(manager, rage::AssetDatabaseChangeKind::Removed,
                       "Scripts/rotate.lua");
    }), "A removed project asset must be removed from the index automatically.");

    manager.closeProject();
    require(!manager.isWatching() && !manager.isOpen(),
            "Closing a project must stop its directory watcher.");

    std::error_code ignored;
    fs::remove_all(root, ignored);
    std::cout << "RAGE asset project manager tests passed.\n";
    return 0;
  } catch (const std::exception& exception) {
    std::error_code ignored;
    fs::remove_all(root, ignored);
    std::cerr << "RAGE asset project manager test failed: "
              << exception.what() << '\n';
    return 1;
  }
}
