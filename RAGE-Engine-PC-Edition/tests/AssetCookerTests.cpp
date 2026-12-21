#include "assets/AssetCooker.hpp"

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
  if (!output) throw std::runtime_error("Could not create test file: " + path.string());
  output << contents;
  if (!output) throw std::runtime_error("Could not write test file: " + path.string());
}

bool containsPath(const std::vector<std::filesystem::path>& paths,
                  const std::filesystem::path& expected) {
  for (const auto& path : paths) {
    if (path.lexically_normal() == expected.lexically_normal()) return true;
  }
  return false;
}
} // namespace

int main() {
  namespace fs = std::filesystem;
  const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = fs::temp_directory_path() /
                    ("rage_asset_cooker_tests_" + std::to_string(suffix));
  const auto source = root / "Source";
  const auto output = root / "Cooked";
  const fs::path destination = "Packages/robot";

  try {
    writeText(source / "Models" / "robot.obj", "original-model-data");
    writeText(source / "Textures" / "albedo.png", "original-texture-data");

    rage::AssetCooker cooker;
    rage::CookedAssetPackage package;
    std::string error;
    require(cooker.cookDirectory(source, output, destination, package, &error),
            "Initial package cooking failed: " + error);

    rage::AssetPackageValidationReport report;
    require(cooker.inspectPackage(package.destinationRoot, report, &error),
            "A freshly cooked package should validate: " + error);
    require(report.manifestReadable && report.valid,
            "A valid package must expose a readable manifest and valid state.");
    require(report.missingFiles.empty() && report.modifiedFiles.empty() &&
            report.unlistedFiles.empty() && report.errors.empty(),
            "A clean package must not report drift.");

    // Simulate a package that has been edited after import: one file changes,
    // another disappears, and a third file is not declared by the manifest.
    writeText(package.destinationRoot / "Models" / "robot.obj", "edited-model-data");
    fs::remove(package.destinationRoot / "Textures" / "albedo.png");
    writeText(package.destinationRoot / "debug-dump.txt", "not-part-of-package");

    require(!cooker.inspectPackage(package.destinationRoot, report, &error),
            "A package with drift must fail inspection.");
    require(report.manifestReadable && !report.valid,
            "Drift findings must be reported even when the manifest itself is readable.");
    require(containsPath(report.modifiedFiles, "Models/robot.obj"),
            "The edited model must be classified as modified.");
    require(containsPath(report.missingFiles, "Textures/albedo.png"),
            "The removed texture must be classified as missing.");
    require(containsPath(report.unlistedFiles, "debug-dump.txt"),
            "The extra file must be classified as unlisted.");
    require(!error.empty(), "Legacy error output must still provide a useful diagnostic.");

    require(!cooker.validatePackage(package.destinationRoot, &error),
            "The backwards-compatible validator must reject packages with drift.");

    // Re-cooking the same destination must clean stale files and restore a
    // package that validates, so the structured report supports safe reimport.
    rage::CookedAssetPackage refreshed;
    require(cooker.cookDirectory(source, output, destination, refreshed, &error),
            "Re-cooking the package failed: " + error);
    require(cooker.inspectPackage(refreshed.destinationRoot, report, &error),
            "A refreshed package should validate: " + error);
    require(!fs::exists(refreshed.destinationRoot / "debug-dump.txt"),
            "Re-cooking must remove undeclared leftovers.");

    std::error_code ignored;
    fs::remove_all(root, ignored);
    std::cout << "RAGE asset cooker diagnostics tests passed.\n";
    return 0;
  } catch (const std::exception& exception) {
    std::error_code ignored;
    fs::remove_all(root, ignored);
    std::cerr << "RAGE asset cooker diagnostics test failed: "
              << exception.what() << '\n';
    return 1;
  }
}
