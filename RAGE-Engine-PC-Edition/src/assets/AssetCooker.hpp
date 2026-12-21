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

// Structured package diagnostics used by the editor and the future asset database.
// A valid manifest can still describe an out-of-date package when files changed.
struct AssetPackageValidationReport {
  bool manifestReadable{false};
  bool valid{false};
  std::vector<std::filesystem::path> missingFiles;
  std::vector<std::filesystem::path> modifiedFiles;
  std::vector<std::filesystem::path> unlistedFiles;
  std::vector<std::string> errors;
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

  // Inspects a package and reports all missing, modified and unlisted files.
  // Returns true only when the package is fully valid; report retains all findings.
  bool inspectPackage(const std::filesystem::path& packageRoot,
                      AssetPackageValidationReport& report,
                      std::string* error = nullptr) const;

  // Backwards-compatible validation entry point.
  bool validatePackage(const std::filesystem::path& packageRoot,
                      std::string* error = nullptr) const;
};

} // namespace rage
