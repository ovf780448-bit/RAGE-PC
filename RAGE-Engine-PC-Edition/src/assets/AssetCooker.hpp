#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace rage {

struct CookedAsset {
  std::filesystem::path source;
  std::filesystem::path destination;
  std::uintmax_t sizeBytes{0};
};

struct CookedAssetFile {
  std::filesystem::path relativePath;
  std::uintmax_t sizeBytes{0};
  std::string fnv1a64;
};

struct CookedAssetPackage {
  std::filesystem::path sourceRoot;
  std::filesystem::path destinationRoot;
  std::filesystem::path manifestPath;
  std::vector<CookedAssetFile> files;
  std::uintmax_t totalSizeBytes{0};
};

class AssetCooker final {
public:
  bool cookFile(const std::filesystem::path& source,
                const std::filesystem::path& outputRoot,
                const std::filesystem::path& relativeDestination,
                CookedAsset& result, std::string* error = nullptr) const;

  // Copies a complete asset directory while preserving its relative layout.
  // The generated manifest records sizes and non-cryptographic FNV-1a checksums.
  bool cookDirectory(const std::filesystem::path& sourceRoot,
                     const std::filesystem::path& outputRoot,
                     const std::filesystem::path& relativeDestination,
                     CookedAssetPackage& result,
                     std::string* error = nullptr) const;

  // Validates every file listed in rage-assets.manifest.json.
  bool validatePackage(const std::filesystem::path& packageRoot,
                      std::string* error = nullptr) const;
};

} // namespace rage
