#include "assets/AssetDatabase.hpp"

#include "assets/AssetDependencyResolver.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <tuple>
#include <utility>

namespace rage {
namespace {

using Json = nlohmann::json;
constexpr const char* kDatabaseFormat = "RAGE Asset Database";
constexpr int kLegacyDatabaseVersion = 1;
constexpr int kDatabaseVersion = 2;

std::string lowerAscii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
    [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return value;
}

std::string pathKey(const std::filesystem::path& path) {
  return lowerAscii(path.lexically_normal().generic_string());
}

bool safeRelativePath(const std::filesystem::path& path) {
  if (path.empty() || path.is_absolute() || path.has_root_name() ||
      path.has_root_directory()) return false;
  for (const auto& component : path) {
    const std::string part = component.string();
    if (component == ".." || component == "." || part.find(':') != std::string::npos ||
        part.find('\\') != std::string::npos) return false;
  }
  const auto normalized = path.lexically_normal();
  return !normalized.empty() && normalized != ".";
}

bool validAssetId(const std::string& value) {
  if (value.size() != 36U) return false;
  for (std::size_t index = 0; index < value.size(); ++index) {
    if (index == 8U || index == 13U || index == 18U || index == 23U) {
      if (value[index] != '-') return false;
    } else if (std::isxdigit(static_cast<unsigned char>(value[index])) == 0) {
      return false;
    }
  }
  return true;
}

std::string makeAssetId() {
  std::array<unsigned char, 16> bytes{};
  std::random_device random;
  for (auto& byte : bytes) byte = static_cast<unsigned char>(random());

  // UUID v4 layout. IDs are identifiers, not security credentials.
  bytes[6] = static_cast<unsigned char>((bytes[6] & 0x0FU) | 0x40U);
  bytes[8] = static_cast<unsigned char>((bytes[8] & 0x3FU) | 0x80U);

  std::ostringstream formatted;
  formatted << std::hex << std::nouppercase << std::setfill('0');
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    if (index == 4U || index == 6U || index == 8U || index == 10U) formatted << '-';
    formatted << std::setw(2) << static_cast<unsigned int>(bytes[index]);
  }
  return formatted.str();
}

std::string fingerprintKey(const AssetDatabaseEntry& entry) {
  return entry.extension + '\n' + std::to_string(entry.sizeBytes) + '\n' + entry.fnv1a64;
}

bool validFingerprint(const std::string& value) {
  if (value.size() != 16U) return false;
  return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
    return std::isxdigit(ch) != 0;
  });
}

bool fingerprintFile(const std::filesystem::path& path,
                     std::uintmax_t& sizeBytes,
                     std::string& fingerprint,
                     std::string* error) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    if (error) *error = "Could not read asset file: " + path.string();
    return false;
  }

  constexpr std::uint64_t offsetBasis = 14695981039346656037ULL;
  constexpr std::uint64_t prime = 1099511628211ULL;
  std::uint64_t hash = offsetBasis;
  std::uintmax_t total = 0;
  std::array<char, 64U * 1024U> buffer{};

  while (input) {
    input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const auto count = input.gcount();
    for (std::streamsize index = 0; index < count; ++index) {
      hash ^= static_cast<unsigned char>(buffer[static_cast<std::size_t>(index)]);
      hash *= prime;
    }
    total += static_cast<std::uintmax_t>(count);
  }
  if (input.bad()) {
    if (error) *error = "I/O error while fingerprinting asset file: " + path.string();
    return false;
  }

  std::ostringstream formatted;
  formatted << std::hex << std::nouppercase << std::setfill('0')
            << std::setw(16) << hash;
  sizeBytes = total;
  fingerprint = formatted.str();
  return true;
}

bool isModelExtension(const std::string& extension) {
  static const std::set<std::string> supported{
    ".3ds", ".abc", ".blend", ".dae", ".fbx", ".glb", ".gltf",
    ".obj", ".ply", ".stl", ".usd", ".usdz", ".wrl", ".x3d"
  };
  return supported.contains(extension);
}

const char* dependencyKindName(AssetDependencyKind kind) {
  switch (kind) {
    case AssetDependencyKind::Model: return "model";
    case AssetDependencyKind::Buffer: return "buffer";
    case AssetDependencyKind::MaterialLibrary: return "material-library";
    case AssetDependencyKind::Texture: return "texture";
    case AssetDependencyKind::ExternalResource: return "external-resource";
  }
  return "external-resource";
}

bool writeJsonAtomically(const std::filesystem::path& databaseFile,
                         const Json& document,
                         std::string* error) {
  try {
    if (databaseFile.empty()) {
      throw std::runtime_error("Asset database output path is empty.");
    }

    const auto parent = databaseFile.parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);

    auto temporary = databaseFile;
    temporary += ".tmp";
    auto backup = databaseFile;
    backup += ".bak";

    std::error_code ec;
    std::filesystem::remove(temporary, ec);
    ec.clear();

    {
      std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
      if (!output) throw std::runtime_error("Could not create temporary asset database file.");
      output << document.dump(2) << '\n';
      output.flush();
      if (!output) throw std::runtime_error("Could not write temporary asset database file.");
    }

    ec.clear();
    const bool hasExisting = std::filesystem::exists(databaseFile, ec);
    if (ec) throw std::runtime_error("Could not inspect existing asset database: " + ec.message());

    if (!hasExisting) {
      std::filesystem::rename(temporary, databaseFile, ec);
      if (ec) throw std::runtime_error("Could not publish asset database: " + ec.message());
    } else {
      std::filesystem::remove(backup, ec);
      if (ec) throw std::runtime_error("Could not remove old asset database backup: " + ec.message());

      std::filesystem::rename(databaseFile, backup, ec);
      if (ec) throw std::runtime_error("Could not preserve previous asset database: " + ec.message());

      std::filesystem::rename(temporary, databaseFile, ec);
      if (ec) {
        const std::string publishError = ec.message();
        std::error_code restoreError;
        std::filesystem::rename(backup, databaseFile, restoreError);
        throw std::runtime_error("Could not publish asset database: " + publishError +
          (restoreError ? "; restoring previous database also failed: " + restoreError.message()
                        : std::string{}));
      }

      std::filesystem::remove(backup, ec);
    }

    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

} // namespace

bool AssetDatabase::load(const std::filesystem::path& databaseFile,
                         std::string* error) {
  try {
    std::ifstream input(databaseFile, std::ios::binary);
    if (!input) throw std::runtime_error("Asset database file does not exist or cannot be read.");

    Json document;
    input >> document;
    if (!document.is_object() ||
        document.value("format", std::string{}) != kDatabaseFormat ||
        !document.contains("version") || !document["version"].is_number_integer()) {
      throw std::runtime_error("Asset database has an unsupported format or version.");
    }

    const int version = document["version"].get<int>();
    if ((version != kLegacyDatabaseVersion && version != kDatabaseVersion) ||
        !document.contains("assets") || !document["assets"].is_array()) {
      throw std::runtime_error("Asset database has an unsupported format or version.");
    }

    std::vector<AssetDatabaseEntry> loaded;
    std::set<std::string> uniquePaths;
    std::set<std::string> uniqueIds;
    loaded.reserve(document["assets"].size());

    for (const auto& value : document["assets"]) {
      if (!value.is_object() ||
          !value.contains("path") || !value["path"].is_string() ||
          !value.contains("extension") || !value["extension"].is_string() ||
          !value.contains("sizeBytes") ||
          !(value["sizeBytes"].is_number_unsigned() ||
            (value["sizeBytes"].is_number_integer() &&
             value["sizeBytes"].get<std::int64_t>() >= 0)) ||
          !value.contains("fnv1a64") || !value["fnv1a64"].is_string()) {
        throw std::runtime_error("Asset database contains an invalid asset record.");
      }

      AssetDatabaseEntry entry;
      entry.relativePath = std::filesystem::u8path(value["path"].get<std::string>());
      entry.extension = value["extension"].get<std::string>();
      entry.sizeBytes = value["sizeBytes"].get<std::uintmax_t>();
      entry.fnv1a64 = lowerAscii(value["fnv1a64"].get<std::string>());

      if (version == kDatabaseVersion) {
        if (!value.contains("id") || !value["id"].is_string()) {
          throw std::runtime_error("Asset database contains an asset without a persistent ID.");
        }
        entry.id = lowerAscii(value["id"].get<std::string>());
      } else {
        // One-time migration from the first database format.
        entry.id = makeAssetId();
      }

      if (!safeRelativePath(entry.relativePath)) {
        throw std::runtime_error("Asset database contains an unsafe relative path: " +
                                 entry.relativePath.string());
      }
      if (!validAssetId(entry.id)) {
        throw std::runtime_error("Asset database contains an invalid asset ID.");
      }
      if (!uniqueIds.insert(entry.id).second) {
        throw std::runtime_error("Asset database contains duplicate asset IDs.");
      }
      if (!validFingerprint(entry.fnv1a64)) {
        throw std::runtime_error("Asset database contains an invalid content fingerprint.");
      }
      if (entry.extension != lowerAscii(entry.relativePath.extension().string())) {
        throw std::runtime_error("Asset database contains an inconsistent file extension: " +
                                 entry.relativePath.string());
      }
      if (!uniquePaths.insert(pathKey(entry.relativePath)).second) {
        throw std::runtime_error("Asset database contains duplicate paths.");
      }
      loaded.push_back(std::move(entry));
    }

    std::set<std::string> loadedIds;
    for (const auto& entry : loaded) loadedIds.insert(entry.id);

    std::vector<AssetDatabaseDependency> loadedDependencies;
    std::set<std::tuple<std::string, std::string, std::string>> uniqueDependencies;
    std::vector<AssetDatabaseDependencyIssue> loadedIssues;

    if (version == kDatabaseVersion) {
      if (!document.contains("dependencies") || !document["dependencies"].is_array() ||
          !document.contains("dependencyIssues") || !document["dependencyIssues"].is_array()) {
        throw std::runtime_error("Asset database dependency records are missing or invalid.");
      }

      for (const auto& value : document["dependencies"]) {
        if (!value.is_object() ||
            !value.contains("sourceAssetId") || !value["sourceAssetId"].is_string() ||
            !value.contains("targetAssetId") || !value["targetAssetId"].is_string() ||
            !value.contains("kind") || !value["kind"].is_string()) {
          throw std::runtime_error("Asset database contains an invalid dependency record.");
        }
        AssetDatabaseDependency dependency{
          lowerAscii(value["sourceAssetId"].get<std::string>()),
          lowerAscii(value["targetAssetId"].get<std::string>()),
          value["kind"].get<std::string>()
        };
        if (!loadedIds.contains(dependency.sourceAssetId) ||
            !loadedIds.contains(dependency.targetAssetId) ||
            dependency.sourceAssetId == dependency.targetAssetId ||
            dependency.kind.empty()) {
          throw std::runtime_error("Asset database dependency references an unknown or invalid asset.");
        }
        const auto key=std::make_tuple(
          dependency.sourceAssetId,dependency.targetAssetId,dependency.kind);
        if (!uniqueDependencies.insert(key).second) {
          throw std::runtime_error("Asset database contains duplicate dependency records.");
        }
        loadedDependencies.push_back(std::move(dependency));
      }

      for (const auto& value : document["dependencyIssues"]) {
        if (!value.is_object() ||
            !value.contains("path") || !value["path"].is_string() ||
            !value.contains("message") || !value["message"].is_string()) {
          throw std::runtime_error("Asset database contains an invalid dependency diagnostic.");
        }
        AssetDatabaseDependencyIssue issue;
        issue.assetPath=std::filesystem::u8path(value["path"].get<std::string>());
        issue.message=value["message"].get<std::string>();
        if (!safeRelativePath(issue.assetPath) || issue.message.empty()) {
          throw std::runtime_error("Asset database contains an unsafe dependency diagnostic.");
        }
        loadedIssues.push_back(std::move(issue));
      }
    }

    std::sort(loaded.begin(), loaded.end(), [](const auto& left, const auto& right) {
      return pathKey(left.relativePath) < pathKey(right.relativePath);
    });
    std::sort(loadedDependencies.begin(),loadedDependencies.end(),[](const auto& left,const auto& right){
      return std::tie(left.sourceAssetId,left.targetAssetId,left.kind) <
             std::tie(right.sourceAssetId,right.targetAssetId,right.kind);
    });
    std::sort(loadedIssues.begin(),loadedIssues.end(),[](const auto& left,const auto& right){
      return pathKey(left.assetPath) < pathKey(right.assetPath);
    });

    entries_ = std::move(loaded);
    dependencies_ = std::move(loadedDependencies);
    dependencyIssues_ = std::move(loadedIssues);
    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

bool AssetDatabase::save(const std::filesystem::path& databaseFile,
                         std::string* error) const {
  Json assets = Json::array();
  for (const auto& entry : entries_) {
    assets.push_back({
      {"id", entry.id},
      {"path", entry.relativePath.generic_string()},
      {"extension", entry.extension},
      {"sizeBytes", entry.sizeBytes},
      {"fnv1a64", entry.fnv1a64}
    });
  }

  Json dependencies = Json::array();
  for (const auto& dependency : dependencies_) {
    dependencies.push_back({
      {"sourceAssetId", dependency.sourceAssetId},
      {"targetAssetId", dependency.targetAssetId},
      {"kind", dependency.kind}
    });
  }

  Json dependencyIssues = Json::array();
  for (const auto& issue : dependencyIssues_) {
    dependencyIssues.push_back({
      {"path", issue.assetPath.generic_string()},
      {"message", issue.message}
    });
  }

  const Json document = {
    {"format", kDatabaseFormat},
    {"version", kDatabaseVersion},
    {"hash", "FNV-1a-64 (non-cryptographic)"},
    {"assets", std::move(assets)},
    {"dependencies", std::move(dependencies)},
    {"dependencyIssues", std::move(dependencyIssues)}
  };
  return writeJsonAtomically(databaseFile, document, error);
}

bool AssetDatabase::refresh(const std::filesystem::path& assetRoot,
                            std::vector<AssetDatabaseChange>& changes,
                            std::string* error) {
  changes.clear();
  try {
    std::error_code ec;
    const auto rootStatus = std::filesystem::symlink_status(assetRoot, ec);
    if (ec || std::filesystem::is_symlink(rootStatus) ||
        !std::filesystem::is_directory(rootStatus)) {
      throw std::runtime_error("Asset database root must be an existing directory without a symlink.");
    }

    const auto canonicalRoot = std::filesystem::canonical(assetRoot, ec);
    if (ec) throw std::runtime_error("Could not resolve asset database root: " + ec.message());

    std::vector<AssetDatabaseEntry> current;
    std::map<std::string, std::size_t> currentByKey;

    for (std::filesystem::recursive_directory_iterator it(canonicalRoot), end;
         it != end; it.increment(ec)) {
      if (ec) throw std::runtime_error("Could not enumerate project assets: " + ec.message());

      const auto status = it->symlink_status(ec);
      if (ec) throw std::runtime_error("Could not inspect asset entry: " + ec.message());
      if (std::filesystem::is_symlink(status)) {
        throw std::runtime_error("Asset database does not follow symbolic links: " +
                                 it->path().string());
      }
      if (std::filesystem::is_directory(status)) continue;
      if (!std::filesystem::is_regular_file(status)) {
        throw std::runtime_error("Asset database encountered a non-regular file: " +
                                 it->path().string());
      }

      AssetDatabaseEntry entry;
      entry.relativePath = it->path().lexically_relative(canonicalRoot);
      if (!safeRelativePath(entry.relativePath)) {
        throw std::runtime_error("Asset database encountered an unsafe path: " +
                                 entry.relativePath.string());
      }
      entry.extension = lowerAscii(entry.relativePath.extension().string());
      std::string fingerprintError;
      if (!fingerprintFile(it->path(), entry.sizeBytes, entry.fnv1a64,
                           &fingerprintError)) {
        throw std::runtime_error(fingerprintError.empty()
          ? "Could not fingerprint project asset: " + entry.relativePath.string()
          : fingerprintError);
      }

      const auto key = pathKey(entry.relativePath);
      if (currentByKey.contains(key)) {
        throw std::runtime_error("Project contains paths that collide on Windows: " +
                                 entry.relativePath.string());
      }
      currentByKey.emplace(key,current.size());
      current.push_back(std::move(entry));
    }
    if (ec) throw std::runtime_error("Could not finish scanning project assets: " + ec.message());

    std::map<std::string, const AssetDatabaseEntry*> previousByKey;
    for (const auto& entry : entries_) previousByKey.emplace(pathKey(entry.relativePath), &entry);

    // Existing paths keep their IDs even when their content changes.
    std::set<std::string> usedIds;
    for (auto& entry : current) {
      const auto key=pathKey(entry.relativePath);
      const auto previous=previousByKey.find(key);
      if (previous==previousByKey.end()) continue;
      entry.id=previous->second->id;
      usedIds.insert(entry.id);
      if (entry.sizeBytes!=previous->second->sizeBytes ||
          entry.fnv1a64!=previous->second->fnv1a64) {
        changes.push_back({AssetDatabaseChangeKind::Modified,entry.relativePath,{}});
      }
    }

    // A unique byte-identical asset that moved or was renamed keeps its ID.
    // Ambiguous identical files deliberately receive new IDs instead.
    std::map<std::string,std::vector<const AssetDatabaseEntry*>> oldByFingerprint;
    std::map<std::string,std::vector<std::size_t>> newByFingerprint;
    for (const auto& previous : entries_) {
      const auto key=pathKey(previous.relativePath);
      if (!currentByKey.contains(key)) oldByFingerprint[fingerprintKey(previous)].push_back(&previous);
    }
    for (std::size_t index=0;index<current.size();++index) {
      if (current[index].id.empty()) newByFingerprint[fingerprintKey(current[index])].push_back(index);
    }

    std::set<std::string> movedPreviousPaths;
    for (const auto& [fingerprint,oldEntries] : oldByFingerprint) {
      const auto newFound=newByFingerprint.find(fingerprint);
      if (oldEntries.size()!=1U || newFound==newByFingerprint.end() ||
          newFound->second.size()!=1U) continue;
      auto& moved=current[newFound->second.front()];
      const auto* previous=oldEntries.front();
      if (usedIds.contains(previous->id)) continue;
      moved.id=previous->id;
      usedIds.insert(moved.id);
      movedPreviousPaths.insert(pathKey(previous->relativePath));
      changes.push_back({
        AssetDatabaseChangeKind::Moved,moved.relativePath,previous->relativePath
      });
    }

    for (auto& entry : current) {
      if (!entry.id.empty()) continue;
      do {
        entry.id=makeAssetId();
      } while (usedIds.contains(entry.id));
      usedIds.insert(entry.id);
      changes.push_back({AssetDatabaseChangeKind::Added,entry.relativePath,{}});
    }

    for (const auto& previous : entries_) {
      const auto key=pathKey(previous.relativePath);
      if (!currentByKey.contains(key) && !movedPreviousPaths.contains(key)) {
        changes.push_back({AssetDatabaseChangeKind::Removed,previous.relativePath,{}});
      }
    }

    std::sort(current.begin(), current.end(), [](const auto& left, const auto& right) {
      return pathKey(left.relativePath) < pathKey(right.relativePath);
    });

    std::map<std::string,std::string> idByPath;
    for (const auto& entry : current) idByPath.emplace(pathKey(entry.relativePath),entry.id);

    std::vector<AssetDatabaseDependency> dependencies;
    std::vector<AssetDatabaseDependencyIssue> dependencyIssues;
    std::set<std::tuple<std::string,std::string,std::string>> uniqueDependencies;
    AssetDependencyResolver resolver;

    for (const auto& entry : current) {
      if (!isModelExtension(entry.extension)) continue;

      AssetDependencyReport report;
      std::string resolveError;
      if (!resolver.resolve(canonicalRoot / entry.relativePath,canonicalRoot,report,&resolveError)) {
        dependencyIssues.push_back({
          entry.relativePath,
          resolveError.empty() ? "Could not resolve model dependencies." : resolveError
        });
        continue;
      }

      for (const auto& dependency : report.dependencies) {
        const auto targetKey=pathKey(dependency.relativePath);
        if (targetKey==pathKey(entry.relativePath)) continue;
        const auto target=idByPath.find(targetKey);
        if (target==idByPath.end()) {
          dependencyIssues.push_back({
            entry.relativePath,
            "Resolved dependency is not indexed: " + dependency.relativePath.generic_string()
          });
          continue;
        }

        const std::string kind=dependencyKindName(dependency.kind);
        const auto key=std::make_tuple(entry.id,target->second,kind);
        if (uniqueDependencies.insert(key).second) {
          dependencies.push_back({entry.id,target->second,kind});
        }
      }
    }

    std::sort(dependencies.begin(),dependencies.end(),[](const auto& left,const auto& right){
      return std::tie(left.sourceAssetId,left.targetAssetId,left.kind) <
             std::tie(right.sourceAssetId,right.targetAssetId,right.kind);
    });
    std::sort(dependencyIssues.begin(),dependencyIssues.end(),[](const auto& left,const auto& right){
      return pathKey(left.assetPath) < pathKey(right.assetPath);
    });
    std::sort(changes.begin(),changes.end(),[](const auto& left,const auto& right){
      const auto leftKey=pathKey(left.relativePath);
      const auto rightKey=pathKey(right.relativePath);
      if(leftKey!=rightKey) return leftKey<rightKey;
      return static_cast<int>(left.kind)<static_cast<int>(right.kind);
    });

    entries_=std::move(current);
    dependencies_=std::move(dependencies);
    dependencyIssues_=std::move(dependencyIssues);
    if(error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    changes.clear();
    if (error) *error = exception.what();
    return false;
  }
}


std::vector<std::string> AssetDatabase::dependentsOf(
    const std::string& assetId, bool transitive) const {
  std::vector<std::string> result;
  if (assetId.empty()) return result;

  std::set<std::string> visited;
  std::vector<std::string> pending{assetId};
  visited.insert(assetId);

  for (std::size_t cursor = 0; cursor < pending.size(); ++cursor) {
    const auto& targetId = pending[cursor];
    for (const auto& dependency : dependencies_) {
      if (dependency.targetAssetId != targetId ||
          !visited.insert(dependency.sourceAssetId).second) continue;

      result.push_back(dependency.sourceAssetId);
      if (transitive) pending.push_back(dependency.sourceAssetId);
    }
  }

  std::sort(result.begin(), result.end());
  return result;
}

} // namespace rage
