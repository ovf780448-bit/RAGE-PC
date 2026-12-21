#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace rage {

enum class AssetDatabaseChangeKind {
  Added,
  Modified,
  Removed,
  Moved
};

struct AssetDatabaseEntry {
  std::string id;
  std::filesystem::path relativePath;
  std::string extension;
  std::uintmax_t sizeBytes{0};
  std::string fnv1a64;
};

struct AssetDatabaseChange {
  AssetDatabaseChangeKind kind{AssetDatabaseChangeKind::Added};
  std::filesystem::path relativePath;
  std::filesystem::path previousPath;
};

struct AssetDatabaseDependency {
  std::string sourceAssetId;
  std::string targetAssetId;
  std::string kind;
};

struct AssetDatabaseDependencyIssue {
  std::filesystem::path assetPath;
  std::string message;
};

class AssetDatabase final {
public:
  // Loads the persisted index. The cache file is normally stored at
  // <project>/.rage/asset-database.json, outside the scanned Assets directory.
  bool load(const std::filesystem::path& databaseFile,
            std::string* error = nullptr);

  // Writes the current index using a temporary file and a backup replacement.
  bool save(const std::filesystem::path& databaseFile,
            std::string* error = nullptr) const;

  // Scans a project's Assets directory, calculates content fingerprints and
  // compares the result with the previous snapshot. A failed scan leaves the
  // previous snapshot untouched.
  bool refresh(const std::filesystem::path& assetRoot,
               std::vector<AssetDatabaseChange>& changes,
               std::string* error = nullptr);

  [[nodiscard]] const std::vector<AssetDatabaseEntry>& entries() const noexcept {
    return entries_;
  }

  [[nodiscard]] const std::vector<AssetDatabaseDependency>& dependencies() const noexcept {
    return dependencies_;
  }

  [[nodiscard]] const std::vector<AssetDatabaseDependencyIssue>& dependencyIssues() const noexcept {
    return dependencyIssues_;
  }

  // Returns asset IDs that depend on the supplied asset. When transitive is
  // true, dependents of dependents are included for reimport invalidation.
  [[nodiscard]] std::vector<std::string> dependentsOf(
      const std::string& assetId, bool transitive = true) const;

private:
  std::vector<AssetDatabaseEntry> entries_;
  std::vector<AssetDatabaseDependency> dependencies_;
  std::vector<AssetDatabaseDependencyIssue> dependencyIssues_;
};

} // namespace rage
