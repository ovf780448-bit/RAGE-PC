#include "assets/AssetCooker.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

namespace rage {
namespace {

using Json = nlohmann::json;
constexpr const char* kManifestName = "rage-assets.manifest.json";

bool safeRelativePath(const std::filesystem::path& path) {
  if (path.empty() || path.is_absolute() || path.has_root_name() ||
      path.has_root_directory()) return false;
  for (const auto& component : path) {
    if (component == "..") return false;
  }
  const auto normalized = path.lexically_normal();
  return !normalized.empty() && normalized != ".";
}

std::string normalizedPathKey(const std::filesystem::path& path) {
  std::string value = path.lexically_normal().generic_string();
  std::transform(value.begin(), value.end(), value.begin(),
    [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return value;
}

bool isWithinPath(const std::filesystem::path& parent,
                  const std::filesystem::path& candidate) {
  if (parent == candidate) return true;
  const auto relative = candidate.lexically_relative(parent);
  return !relative.empty() && *relative.begin() != "..";
}

bool hasSymlink(const std::filesystem::path& root, std::string* error) {
  std::error_code ec;
  const auto rootStatus = std::filesystem::symlink_status(root, ec);
  if (ec) {
    if (error) *error = "Could not inspect asset directory: " + ec.message();
    return true;
  }
  if (std::filesystem::is_symlink(rootStatus)) {
    if (error) *error = "Asset packages cannot contain symbolic links.";
    return true;
  }
  if (!std::filesystem::exists(rootStatus)) return false;

  for (std::filesystem::recursive_directory_iterator it(root), end; it != end; it.increment(ec)) {
    if (ec) {
      if (error) *error = "Could not inspect asset directory: " + ec.message();
      return true;
    }
    const auto status = it->symlink_status(ec);
    if (ec) {
      if (error) *error = "Could not inspect asset entry: " + ec.message();
      return true;
    }
    if (std::filesystem::is_symlink(status)) {
      if (error) *error = "Asset packages cannot contain symbolic links: " + it->path().string();
      return true;
    }
  }
  return false;
}

bool calculateFingerprint(const std::filesystem::path& path,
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
    const std::streamsize count = input.gcount();
    for (std::streamsize index = 0; index < count; ++index) {
      hash ^= static_cast<unsigned char>(buffer[static_cast<std::size_t>(index)]);
      hash *= prime;
    }
    total += static_cast<std::uintmax_t>(count);
  }
  if (input.bad()) {
    if (error) *error = "I/O error while reading asset file: " + path.string();
    return false;
  }

  std::ostringstream formatted;
  formatted << std::hex << std::nouppercase << std::setfill('0') << std::setw(16) << hash;
  sizeBytes = total;
  fingerprint = formatted.str();
  return true;
}

} // namespace

bool AssetCooker::cookFile(const std::filesystem::path& source,
                           const std::filesystem::path& outputRoot,
                           const std::filesystem::path& relativeDestination,
                           CookedAsset& result, std::string* error) const {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(source, ec) || ec) {
    if (error) *error = "Asset source is not a readable regular file: " + source.string();
    return false;
  }
  if (!safeRelativePath(relativeDestination)) {
    if (error) *error = "Cooked asset destination must be a safe non-empty relative path.";
    return false;
  }
  const auto destination = (outputRoot / relativeDestination).lexically_normal();
  const auto normalizedRoot = outputRoot.lexically_normal();
  const auto relativeToRoot = destination.lexically_relative(normalizedRoot);
  if (relativeToRoot.empty() || *relativeToRoot.begin() == "..") {
    if (error) *error = "Cooked asset destination escapes the output directory.";
    return false;
  }
  std::filesystem::create_directories(destination.parent_path(), ec);
  if (ec) {
    if (error) *error = "Could not create cooked asset directory: " + ec.message();
    return false;
  }
  std::filesystem::copy_file(source, destination,
    std::filesystem::copy_options::overwrite_existing, ec);
  if (ec) {
    if (error) *error = "Could not copy cooked asset: " + ec.message();
    return false;
  }
  result.source = source;
  result.destination = destination;
  result.sizeBytes = std::filesystem::file_size(destination, ec);
  if (ec) {
    if (error) *error = "Could not query cooked asset size: " + ec.message();
    return false;
  }
  if (error) error->clear();
  return true;
}

bool AssetCooker::cookDirectory(const std::filesystem::path& sourceRoot,
                                const std::filesystem::path& outputRoot,
                                const std::filesystem::path& relativeDestination,
                                CookedAssetPackage& result,
                                std::string* error) const {
  try {
    if (!safeRelativePath(relativeDestination)) {
      throw std::runtime_error("Asset package destination must be a safe non-empty relative path.");
    }
    std::error_code ec;
    const auto sourceStatus = std::filesystem::symlink_status(sourceRoot, ec);
    if (ec || std::filesystem::is_symlink(sourceStatus) ||
        !std::filesystem::is_directory(sourceStatus)) {
      throw std::runtime_error("Asset package source must be an existing directory without a symlink root.");
    }

    const auto canonicalSource = std::filesystem::canonical(sourceRoot, ec);
    if (ec) throw std::runtime_error("Could not resolve asset source directory: " + ec.message());

    const auto absoluteOutput = std::filesystem::absolute(outputRoot, ec).lexically_normal();
    if (ec) throw std::runtime_error("Could not resolve asset output directory: " + ec.message());
    const auto destination = (absoluteOutput / relativeDestination).lexically_normal();
    if (isWithinPath(canonicalSource, destination) ||
        isWithinPath(destination, canonicalSource)) {
      throw std::runtime_error("Asset package source and destination directories must not overlap.");
    }

    std::vector<std::filesystem::path> sourceFiles;
    for (std::filesystem::recursive_directory_iterator it(canonicalSource), end; it != end; it.increment(ec)) {
      if (ec) throw std::runtime_error("Could not enumerate asset source: " + ec.message());
      const auto status = it->symlink_status(ec);
      if (ec) throw std::runtime_error("Could not inspect asset source entry: " + ec.message());
      if (std::filesystem::is_symlink(status)) {
        throw std::runtime_error("Asset source contains a symbolic link: " + it->path().string());
      }
      if (std::filesystem::is_directory(status)) continue;
      if (!std::filesystem::is_regular_file(status)) {
        throw std::runtime_error("Asset source contains a non-regular file: " + it->path().string());
      }
      sourceFiles.push_back(it->path());
    }
    std::sort(sourceFiles.begin(), sourceFiles.end());

    if (sourceFiles.empty()) throw std::runtime_error("Asset source directory contains no files.");

    ec.clear();
    const auto destinationStatus = std::filesystem::symlink_status(destination, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) {
      throw std::runtime_error("Could not inspect existing asset package directory: " + ec.message());
    }
    if (!ec && std::filesystem::exists(destinationStatus)) {
      if (std::filesystem::is_symlink(destinationStatus) ||
          !std::filesystem::is_directory(destinationStatus)) {
        throw std::runtime_error("Asset package destination must be a real directory, not a file or symbolic link.");
      }
      if (hasSymlink(destination, error)) {
        throw std::runtime_error(error && !error->empty()
          ? *error : "Asset package destination contains a symbolic link.");
      }
      std::filesystem::remove_all(destination, ec);
      if (ec) throw std::runtime_error("Could not clear previous asset package: " + ec.message());
    }

    ec.clear();
    std::filesystem::create_directories(destination, ec);
    if (ec) throw std::runtime_error("Could not create asset package directory: " + ec.message());

    const auto manifestPath = destination / kManifestName;
    std::filesystem::remove(manifestPath, ec);
    if (ec) throw std::runtime_error("Could not replace previous asset package manifest: " + ec.message());

    CookedAssetPackage cooked;
    cooked.sourceRoot = canonicalSource;
    cooked.destinationRoot = destination;
    cooked.manifestPath = manifestPath;
    Json manifestFiles = Json::array();

    for (const auto& sourceFile : sourceFiles) {
      const auto relative = sourceFile.lexically_relative(canonicalSource);
      if (!safeRelativePath(relative)) {
        throw std::runtime_error("Asset source contains an unsafe relative path: " + relative.string());
      }
      const auto target = destination / relative;
      std::filesystem::create_directories(target.parent_path(), ec);
      if (ec) throw std::runtime_error("Could not create package subdirectory: " + ec.message());
      std::filesystem::copy_file(sourceFile, target,
        std::filesystem::copy_options::overwrite_existing, ec);
      if (ec) throw std::runtime_error("Could not copy asset " + relative.string() + ": " + ec.message());

      CookedAssetFile entry;
      entry.relativePath = relative;
      if (!calculateFingerprint(target, entry.sizeBytes, entry.fnv1a64, error)) {
        throw std::runtime_error(error && !error->empty() ? *error : "Could not fingerprint copied asset.");
      }
      if (cooked.totalSizeBytes > std::numeric_limits<std::uintmax_t>::max() - entry.sizeBytes) {
        throw std::runtime_error("Asset package total size overflowed.");
      }
      cooked.totalSizeBytes += entry.sizeBytes;
      manifestFiles.push_back({
        {"path", relative.generic_string()},
        {"sizeBytes", entry.sizeBytes},
        {"fnv1a64", entry.fnv1a64}
      });
      cooked.files.push_back(std::move(entry));
    }

    const Json manifest = {
      {"format", "RAGE Asset Package"},
      {"version", 1},
      {"checksum", "FNV-1a-64 (non-cryptographic)"},
      {"files", std::move(manifestFiles)}
    };
    std::ofstream manifestOutput(manifestPath, std::ios::binary | std::ios::trunc);
    if (!manifestOutput) throw std::runtime_error("Could not create asset package manifest.");
    manifestOutput << manifest.dump(2) << '\n';
    manifestOutput.flush();
    if (!manifestOutput) throw std::runtime_error("Could not write asset package manifest.");

    result = std::move(cooked);
    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

bool AssetCooker::inspectPackage(const std::filesystem::path& packageRoot,
                                  AssetPackageValidationReport& report,
                                  std::string* error) const {
  report = {};
  if (error) error->clear();

  const auto addError = [&](std::string message) {
    report.errors.push_back(std::move(message));
  };
  const auto finish = [&]() {
    report.valid = report.manifestReadable &&
      report.errors.empty() && report.missingFiles.empty() &&
      report.modifiedFiles.empty() && report.unlistedFiles.empty();

    if (error && !report.valid) {
      if (!report.errors.empty()) {
        *error = report.errors.front();
      } else if (!report.missingFiles.empty()) {
        *error = "Asset package file is missing: " + report.missingFiles.front().string();
      } else if (!report.modifiedFiles.empty()) {
        *error = "Asset package file differs from its manifest: " +
                 report.modifiedFiles.front().string();
      } else if (!report.unlistedFiles.empty()) {
        *error = "Asset package contains an unlisted file: " +
                 report.unlistedFiles.front().string();
      } else {
        *error = "Asset package is invalid.";
      }
    }
    return report.valid;
  };

  try {
    std::error_code ec;
    if (!std::filesystem::is_directory(packageRoot, ec) || ec) {
      addError("Asset package directory does not exist.");
      return finish();
    }

    std::string symlinkError;
    if (hasSymlink(packageRoot, &symlinkError)) {
      addError(symlinkError.empty()
        ? "Asset package contains a symbolic link." : symlinkError);
      return finish();
    }

    const auto manifestPath = packageRoot / kManifestName;
    std::ifstream manifestInput(manifestPath, std::ios::binary);
    if (!manifestInput) {
      addError("Asset package manifest is missing or unreadable.");
      return finish();
    }

    Json manifest;
    try {
      manifestInput >> manifest;
    } catch (const std::exception& exception) {
      addError("Could not parse asset package manifest: " + std::string(exception.what()));
      return finish();
    }

    if (!manifest.is_object() ||
        manifest.value("format", std::string{}) != "RAGE Asset Package" ||
        manifest.value("version", 0) != 1 ||
        !manifest.contains("files") || !manifest["files"].is_array()) {
      addError("Asset package manifest has an unsupported format or version.");
      return finish();
    }
    report.manifestReadable = true;

    std::set<std::string> uniquePaths;
    for (const auto& file : manifest["files"]) {
      if (!file.is_object() || !file.contains("path") || !file["path"].is_string() ||
          !file.contains("sizeBytes") ||
          !(file["sizeBytes"].is_number_unsigned() ||
            (file["sizeBytes"].is_number_integer() &&
             file["sizeBytes"].get<std::int64_t>() >= 0)) ||
          !file.contains("fnv1a64") || !file["fnv1a64"].is_string()) {
        addError("Asset package manifest contains an invalid file record.");
        continue;
      }

      const auto relative = std::filesystem::u8path(file["path"].get<std::string>());
      if (!safeRelativePath(relative)) {
        addError("Asset package manifest contains an unsafe path: " + relative.string());
        continue;
      }

      const std::string key = normalizedPathKey(relative);
      if (!uniquePaths.insert(key).second) {
        addError("Asset package manifest contains a duplicate path: " + relative.string());
        continue;
      }

      const auto assetPath = packageRoot / relative;
      const auto status = std::filesystem::symlink_status(assetPath, ec);
      if (ec || std::filesystem::is_symlink(status) ||
          !std::filesystem::is_regular_file(status)) {
        report.missingFiles.push_back(relative);
        ec.clear();
        continue;
      }

      std::uintmax_t actualSize = 0;
      std::string actualHash;
      std::string fingerprintError;
      if (!calculateFingerprint(assetPath, actualSize, actualHash, &fingerprintError)) {
        addError(fingerprintError.empty()
          ? "Could not fingerprint packaged asset: " + relative.string()
          : fingerprintError);
        continue;
      }

      const auto expectedSize = file["sizeBytes"].get<std::uintmax_t>();
      const auto expectedHash = file["fnv1a64"].get<std::string>();
      if (actualSize != expectedSize || actualHash != expectedHash) {
        report.modifiedFiles.push_back(relative);
      }
    }

    // A portable package is an exact file set. Report every undeclared file
    // rather than stopping at the first stale or unexpected entry.
    for (std::filesystem::recursive_directory_iterator it(packageRoot), end;
         it != end; it.increment(ec)) {
      if (ec) {
        addError("Could not enumerate asset package: " + ec.message());
        ec.clear();
        break;
      }
      const auto status = it->symlink_status(ec);
      if (ec) {
        addError("Could not inspect packaged asset: " + ec.message());
        ec.clear();
        continue;
      }
      if (std::filesystem::is_directory(status)) continue;
      if (!std::filesystem::is_regular_file(status)) {
        addError("Asset package contains a non-regular file: " + it->path().string());
        continue;
      }

      const auto relative = it->path().lexically_relative(packageRoot);
      if (relative == kManifestName) continue;
      if (!uniquePaths.contains(normalizedPathKey(relative))) {
        report.unlistedFiles.push_back(relative);
      }
    }
  } catch (const std::exception& exception) {
    addError(exception.what());
  }

  return finish();
}

bool AssetCooker::validatePackage(const std::filesystem::path& packageRoot,
                                  std::string* error) const {
  AssetPackageValidationReport report;
  return inspectPackage(packageRoot, report, error);
}
} // namespace rage
