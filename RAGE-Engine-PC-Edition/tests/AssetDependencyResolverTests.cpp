#include "assets/AssetDependencyResolver.hpp"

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

bool hasDependency(const rage::AssetDependencyReport& report,
                   const std::filesystem::path& relative,
                   rage::AssetDependencyKind kind) {
  for (const auto& dependency : report.dependencies) {
    if (dependency.relativePath == relative && dependency.kind == kind) return true;
  }
  return false;
}
}

int main() {
  namespace fs = std::filesystem;
  const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = fs::temp_directory_path() /
                    ("rage_asset_dependency_tests_" + std::to_string(suffix));
  const auto assets = root / "Assets";
  const auto output = root / "Cooked";

  try {
    // glTF external buffers and images: data URIs are embedded and skipped,
    // while percent-encoded local filenames are resolved and packaged.
    writeText(assets / "Models" / "Robot.gltf",
      R"({"asset":{"version":"2.0"},"buffers":[{"uri":"../Buffers/robot.bin","byteLength":4},{"uri":"../Buffers/robot-extra.bin","byteLength":4},{"uri":"data:application/octet-stream;base64,AAAA"}],"images":[{"uri":"../Textures/albedo%20map.png"}]})");
    writeText(assets / "Buffers" / "robot.bin", "mesh");
    writeText(assets / "Buffers" / "robot-extra.bin", "mesh-extra");
    writeText(assets / "Textures" / "albedo map.png", "rgba");

    // OBJ -> MTL -> texture chain, including a common MTL map option.
    writeText(assets / "Models" / "Props" / "crate.obj",
      "mtllib ../../Materials/crate.mtl\n"
      "v 0 0 0\n"
      "v 1 0 0\n"
      "v 0 1 0\n"
      "f 1 2 3\n");
    writeText(assets / "Materials" / "crate.mtl",
      "newmtl Crate\n"
      "Kd 1 1 1\n"
      "map_Kd -s 1 1 1 \"../Textures/crate diffuse.png\"\n"
      "bump -bm 0.6 ../Textures/crate_normal.png\n"
      "map_Kd -clamp on \"..\\Textures\\windows_albedo.png\"\n");
    writeText(assets / "Textures" / "crate diffuse.png", "diffuse");
    writeText(assets / "Textures" / "crate_normal.png", "normal");
    writeText(assets / "Textures" / "windows_albedo.png", "windows-path-texture");

    rage::AssetDependencyResolver resolver;
    rage::AssetDependencyReport gltfReport;
    std::string error;
    const bool gltfResolved = resolver.resolve(assets / "Models" / "Robot.gltf", assets,
                                               gltfReport, &error);
    require(gltfResolved, "glTF dependency resolution failed: " +
            (error.empty() ? std::string("<no diagnostic supplied>") : error));
    require(error.empty(), "Successful glTF resolution must clear the previous diagnostic.");
    require(gltfReport.dependencies.size() == 4U,
            "glTF report must contain the model, both external buffers and the external image.");
    require(hasDependency(gltfReport, "Models/Robot.gltf", rage::AssetDependencyKind::Model),
            "glTF source model must be included.");
    require(hasDependency(gltfReport, "Buffers/robot.bin", rage::AssetDependencyKind::Buffer),
            "glTF external buffer must be discovered.");
    require(hasDependency(gltfReport, "Buffers/robot-extra.bin", rage::AssetDependencyKind::Buffer),
            "A second glTF external buffer must be discovered after the dependency queue grows.");
    require(hasDependency(gltfReport, "Textures/albedo map.png", rage::AssetDependencyKind::Texture),
            "glTF percent-encoded image URI must be decoded.");

    // Cook the glTF package as well as resolving it. This catches path changes
    // introduced by staging and proves the external buffer/image remain beside
    // the model in the cooked directory with their original relative layout.
    rage::CookedAssetPackage gltfPackage;
    rage::AssetDependencyReport cookedGltfReport;
    require(resolver.cookModel(assets / "Models" / "Robot.gltf", assets, output,
                               "portable/robot", gltfPackage, &cookedGltfReport, &error),
            "Cooking glTF dependency package failed: " +
            (error.empty() ? std::string("<no diagnostic supplied>") : error));
    require(gltfPackage.files.size() == 4U,
            "Cooked glTF package must contain model, both external buffers and external image.");
    require(fs::exists(gltfPackage.destinationRoot / "Models/Robot.gltf") &&
            fs::exists(gltfPackage.destinationRoot / "Buffers/robot.bin") &&
            fs::exists(gltfPackage.destinationRoot / "Buffers/robot-extra.bin") &&
            fs::exists(gltfPackage.destinationRoot / "Textures/albedo map.png"),
            "Cooked glTF package must preserve all relative dependency paths.");
    rage::AssetDependencyReport relativeGltfReport;
    const bool relativeGltfResolved = resolver.resolve(
      "Models/Robot.gltf", assets, relativeGltfReport, &error);
    require(relativeGltfResolved,
            "Asset-root-relative model paths must be accepted: " + error);

    rage::AssetDependencyReport objReport;
    const bool objResolved = resolver.resolve(assets / "Models" / "Props" / "crate.obj",
                                              assets, objReport, &error);
    require(objResolved, "OBJ dependency resolution failed: " + error);
    require(hasDependency(objReport, "Materials/crate.mtl",
                          rage::AssetDependencyKind::MaterialLibrary),
            "OBJ material library must be discovered.");
    require(hasDependency(objReport, "Textures/crate diffuse.png",
                          rage::AssetDependencyKind::Texture),
            "MTL diffuse texture path with spaces must be discovered.");
    require(hasDependency(objReport, "Textures/crate_normal.png",
                          rage::AssetDependencyKind::Texture),
            "MTL bump texture must be discovered.");
    require(hasDependency(objReport, "Textures/windows_albedo.png",
                          rage::AssetDependencyKind::Texture),
            "Quoted Windows-style MTL paths must preserve backslash separators.");

    rage::CookedAssetPackage package;
    rage::AssetDependencyReport cookedReport;
    const bool objCooked = resolver.cookModel(
      assets / "Models" / "Props" / "crate.obj", assets, output,
      "portable/crate", package, &cookedReport, &error);
    require(objCooked, "Cooking OBJ dependency package failed: " + error);
    require(package.files.size() == 5U,
            "Cooked OBJ package must contain model, MTL and all three textures.");
    require(package.sourceRoot == fs::canonical(assets),
            "Cooked model package must report the original project asset root.");
    require(fs::exists(package.destinationRoot / "Models/Props/crate.obj"),
            "Cooked package must preserve the model relative path.");
    require(fs::exists(package.destinationRoot / "Materials/crate.mtl"),
            "Cooked package must include the material library.");
    require(fs::exists(package.destinationRoot / "Textures/crate diffuse.png") &&
            fs::exists(package.destinationRoot / "Textures/crate_normal.png") &&
            fs::exists(package.destinationRoot / "Textures/windows_albedo.png"),
            "Cooked package must include every referenced texture file.");

    rage::AssetCooker cooker;
    require(cooker.validatePackage(package.destinationRoot, &error),
            "Cooked dependency package must pass manifest validation: " + error);

    // A missing dependency and a traversal outside the configured asset root
    // must fail clearly instead of silently producing an incomplete package.
    writeText(assets / "Models" / "Missing.gltf",
      R"({"asset":{"version":"2.0"},"buffers":[{"uri":"../Buffers/missing.bin","byteLength":4}]})");
    rage::AssetDependencyReport missingReport;
    require(!resolver.resolve(assets / "Models" / "Missing.gltf", assets,
                              missingReport, &error),
            "Missing external glTF buffer must be rejected.");
    require(error.find("missing") != std::string::npos ||
            error.find("regular file") != std::string::npos,
            "Missing dependency error should identify the unresolved file.");

    const auto outside = root / "outside.bin";
    writeText(outside, "outside");
    writeText(assets / "Models" / "Escape.gltf",
      R"({"asset":{"version":"2.0"},"buffers":[{"uri":"../../outside.bin","byteLength":7}]})");
    rage::AssetDependencyReport escapeReport;
    require(!resolver.resolve(assets / "Models" / "Escape.gltf", assets,
                              escapeReport, &error),
            "Dependency traversal outside assetRoot must be rejected.");

    std::error_code ignored;
    fs::remove_all(root, ignored);
    std::cout << "RAGE asset dependency resolver tests passed.\n";
    return 0;
  } catch (const std::exception& exception) {
    std::error_code ignored;
    fs::remove_all(root, ignored);
    std::cerr << "RAGE asset dependency resolver test failed: "
              << exception.what() << '\n';
    return 1;
  }
}
