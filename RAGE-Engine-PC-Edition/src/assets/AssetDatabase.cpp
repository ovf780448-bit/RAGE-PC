#include "assets/AssetDatabase.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace rage {
namespace {

using Json = nlohmann::json;
constexpr const char* kDatabaseFormat = "RAGE Asset Database";
constexpr int kDatabaseVersion = 1;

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
        document.value("version", 0) != kDatabaseVersion ||
        !document.contains("assets") || !document["assets"].is_array()) {
      throw std::runtime_error("Asset database has an unsupported format or version.");
    }

    std::vector<AssetDatabaseEntry> loaded;
    std::set<std::string> uniquePaths;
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

      if (!safeRelativePath(entry.relativePath)) {
        throw std::runtime_error("Asset database contains an unsafe relative path: " +
                                 entry.relativePath.string());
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

    std::sort(loaded.begin(), loaded.end(), [](const auto& left, const auto& right) {
      return pathKey(left.relativePath) < pathKey(right.relativePath);
    });
    entries_ = std::move(loaded);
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
      {"path", entry.relativePath.generic_string()},
      {"extension", entry.extension},
      {"sizeBytes", entry.sizeBytes},
      {"fnv1a64", entry.fnv1a64}
    });
  }

  const Json document = {
    {"format", kDatabaseFormat},
    {"version", kDatabaseVersion},
    {"hash", "FNV-1a-64 (non-cryptographic)"},
    {"assets", std::move(assets)}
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
    std::map<std::string, AssetDatabaseEntry> currentByKey;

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
      if (!currentByKey.emplace(key, entry).second) {
        throw std::runtime_error("Project contains paths that collide on Windows: " +
                                 entry.relativePath.string());
      }
      current.push_back(std::move(entry));
    }
    if (ec) throw std::runtime_error("Could not finish scanning project assets: " + ec.message());

    std::map<std::string, const AssetDatabaseEntry*> previousByKey;
    for (const auto& entry : entries_) {
      previousByKey.emplace(pathKey(entry.relativePath), &entry);
    }

    for (const auto& entry : current) {
      const auto key = pathKey(entry.relativePath);
      const auto previous = previousByKey.find(key);
      if (previous == previousByKey.end()) {
        changes.push_back({AssetDatabaseChangeKind::Added, entry.relativePath});
      } else if (previous->second->sizeBytes != entry.sizeBytes ||
                 previous->second->fnv1a64 != entry.fnv1a64) {
        changes.push_back({AssetDatabaseChangeKind::Modified, entry.relativePath});
      }
    }

    std::set<std::string> currentKeys;
    for (const auto& entry : current) currentKeys.insert(pathKey(entry.relativePath));
    for (const auto& entry : entries_) {
      if (!currentKeys.contains(pathKey(entry.relativePath))) {
        changes.push_back({AssetDatabaseChangeKind::Removed, entry.relativePath});
      }
    }

    std::sort(current.begin(), current.end(), [](const auto& left, const auto& right) {
      return pathKey(left.relativePath) < pathKey(right.relativePath);
    });
    std::sort(changes.begin(), changes.end(), [](const auto& left, const auto& right) {
      const auto leftKey = pathKey(left.relativePath);
      const auto rightKey = pathKey(right.relativePath);
      if (leftKey != rightKey) return leftKey < rightKey;
      return static_cast<int>(left.kind) < static_cast<int>(right.kind);
    });

    entries_ = std::move(current);
    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    changes.clear();
    if (error) *error = exception.what();
    return false;
  }
}

} // namespace rage
