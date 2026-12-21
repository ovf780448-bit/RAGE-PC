#pragma once

#include "assets/AssetCooker.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace rage {

enum class AssetDependencyKind {
  Model,
  Buffer,
  MaterialLibrary,
  Texture,
  ExternalResource
};

struct AssetDependency {
  std::filesystem::path sourcePath;
  std::filesystem::path relativePath;
  AssetDependencyKind kind{AssetDependencyKind::ExternalResource};
};

struct AssetDependencyReport {
  std::filesystem::path assetRoot;
  std::filesystem::path modelPath;
  std::vector<AssetDependency> dependencies;
};

class AssetDependencyResolver final {
public:
  // Resolves project-local dependencies. Absolute paths, remote URIs,
  // missing files, symbolic links and paths escaping assetRoot are rejected.
  bool resolve(const std::filesystem::path& modelFile,
               const std::filesystem::path& assetRoot,
               AssetDependencyReport& report,
               std::string* error = nullptr) const;

  // Resolves dependencies and cooks only the model plus its discovered files.
  // The package keeps their paths relative to assetRoot.
  bool cookModel(const std::filesystem::path& modelFile,
                 const std::filesystem::path& assetRoot,
                 const std::filesystem::path& outputRoot,
                 const std::filesystem::path& relativeDestination,
                 CookedAssetPackage& package,
                 AssetDependencyReport* report = nullptr,
                 std::string* error = nullptr) const;
};

} // namespace rage
