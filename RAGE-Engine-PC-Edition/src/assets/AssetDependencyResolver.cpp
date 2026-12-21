#include "assets/AssetDependencyResolver.hpp"

#include <assimp/Importer.hpp>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace rage {
namespace {

using Json = nlohmann::json;
std::atomic<std::uint64_t> g_stageCounter{0};

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
    [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return value;
}

std::string trim(std::string value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const auto last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1U);
}

bool isWithin(const std::filesystem::path& root,
              const std::filesystem::path& candidate) {
  if (root == candidate) return true;
  const auto relative = candidate.lexically_relative(root);
  return !relative.empty() && *relative.begin() != "..";
}

bool tokenizeQuoted(const std::string& line,
                    std::vector<std::string>& tokens) {
  tokens.clear();
  std::string token;
  char quote = 0;
  for (std::size_t index = 0; index < line.size(); ++index) {
    const char ch = line[index];
    if (ch == '\\' && index + 1U < line.size()) {
      const char next = line[index + 1U];
      const bool escapedSpace = std::isspace(static_cast<unsigned char>(next)) != 0;
      const bool escapedQuote = next == '"' || next == '\'';
      if (escapedSpace || (quote != 0 && (next == quote || next == '\\')) ||
          (quote == 0 && escapedQuote)) {
        token.push_back(next);
        ++index;
        continue;
      }
      // A backslash before an ordinary character is a Windows path separator,
      // not an escape sequence. Preserve it inside quoted MTL/OBJ paths.
      token.push_back(ch);
      continue;
    }
    if ((ch == '"' || ch == '\'') && (quote == 0 || quote == ch)) {
      quote = quote == 0 ? ch : 0;
      continue;
    }
    if (std::isspace(static_cast<unsigned char>(ch)) && quote == 0) {
      if (!token.empty()) {
        tokens.push_back(std::move(token));
        token.clear();
      }
      continue;
    }
    token.push_back(ch);
  }
  if (quote != 0) return false;
  if (!token.empty()) tokens.push_back(std::move(token));
  return true;
}

bool percentDecode(const std::string& input, std::string& output) {
  output.clear();
  output.reserve(input.size());
  const auto hexValue = [](char ch) -> int {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
  };
  for (std::size_t index = 0; index < input.size(); ++index) {
    if (input[index] != '%') {
      output.push_back(input[index]);
      continue;
    }
    if (index + 2U >= input.size()) return false;
    const int high = hexValue(input[index + 1U]);
    const int low = hexValue(input[index + 2U]);
    if (high < 0 || low < 0) return false;
    const char decoded = static_cast<char>((high << 4) | low);
    if (decoded == '\0') return false;
    output.push_back(decoded);
    index += 2U;
  }
  return true;
}

bool isDataUri(const std::string& uri) {
  return uri.size() >= 5U && lower(uri.substr(0, 5U)) == "data:";
}

bool decodeLocalUri(const std::string& authored,
                    std::filesystem::path& path,
                    std::string* error) {
  if (isDataUri(authored)) return false;
  const auto colon = authored.find(':');
  const auto slash = authored.find('/');
  if (colon != std::string::npos &&
      (slash == std::string::npos || colon < slash)) {
    if (error) *error = "Remote or scheme-based asset URI cannot be packaged: " + authored;
    return false;
  }
  if (authored.rfind("//", 0) == 0) {
    if (error) *error = "Network asset URI cannot be packaged: " + authored;
    return false;
  }
  std::string uriPath = authored;
  const auto suffixBeforeDecode = uriPath.find_first_of("?#");
  if (suffixBeforeDecode != std::string::npos) uriPath.resize(suffixBeforeDecode);
  std::string decoded;
  if (!percentDecode(uriPath, decoded)) {
    if (error) *error = "Asset URI contains invalid percent encoding: " + authored;
    return false;
  }
  if (decoded.empty()) {
    if (error) *error = "Asset URI resolves to an empty local path.";
    return false;
  }
  path = std::filesystem::u8path(decoded);
  if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) {
    if (error) *error = "Absolute asset URI is not portable: " + authored;
    return false;
  }
  return true;
}

bool numericToken(const std::string& value) {
  if (value.empty()) return false;
  char* end = nullptr;
  std::strtod(value.c_str(), &end);
  return end != value.c_str() && *end == '\0';
}

std::string materialMapPath(const std::vector<std::string>& tokens) {
  std::size_t index = 0;
  const auto consume = [&](std::size_t count, std::size_t& cursor) {
    for (std::size_t i = 0; i < count && cursor < tokens.size(); ++i) ++cursor;
  };
  while (index < tokens.size() && !tokens[index].empty() && tokens[index][0] == '-') {
    const std::string option = lower(tokens[index++]);
    if (option == "-o" || option == "-s" || option == "-t") {
      std::size_t consumed = 0;
      while (index < tokens.size() && consumed < 3U && numericToken(tokens[index])) {
        ++index;
        ++consumed;
      }
    } else if (option == "-mm") {
      consume(2U, index);
    } else if (option == "-blendu" || option == "-blendv" || option == "-boost" ||
               option == "-texres" || option == "-clamp" || option == "-bm" ||
               option == "-imfchan" || option == "-type" || option == "-cc" ||
               option == "-colorspace" || option == "-mipmap") {
      consume(1U, index);
    } else {
      // Unknown options are not guessed; the remaining tokens are retained as
      // a path, allowing newer MTL extensions to fail with a useful missing-file error.
      break;
    }
  }
  if (index >= tokens.size()) return {};
  std::string path = tokens[index++];
  while (index < tokens.size()) {
    path.push_back(' ');
    path += tokens[index++];
  }
  return trim(std::move(path));
}

class ResolverState final {
public:
  ResolverState(const std::filesystem::path& root, AssetDependencyReport& output,
                std::string* error)
    : root_(root), output_(output), error_(error) {}

  bool addFile(const std::filesystem::path& candidate,
               AssetDependencyKind kind,
               std::filesystem::path& canonicalOut) {
    std::error_code ec;
    const auto lexical = candidate.lexically_normal();
    if (!isWithin(root_, lexical)) {
      fail("Asset dependency escapes the project asset root: " + candidate.string());
      return false;
    }

    auto cursor = root_;
    const auto relative = lexical.lexically_relative(root_);
    for (const auto& component : relative) {
      cursor /= component;
      const auto status = std::filesystem::symlink_status(cursor, ec);
      if (ec) {
        fail("Could not inspect asset dependency " + cursor.string() + ": " + ec.message());
        return false;
      }
      if (std::filesystem::is_symlink(status)) {
        fail("Symbolic links are not allowed in portable asset dependencies: " + cursor.string());
        return false;
      }
    }

    const auto canonical = std::filesystem::canonical(lexical, ec);
    if (ec || !std::filesystem::is_regular_file(canonical, ec) || ec) {
      fail("Required asset dependency is missing or is not a regular file: " + lexical.string());
      return false;
    }
    if (!isWithin(root_, canonical)) {
      fail("Resolved asset dependency escapes the project asset root: " + canonical.string());
      return false;
    }

    const auto relativeCanonical = canonical.lexically_relative(root_);
    if (relativeCanonical.empty() || relativeCanonical == ".") {
      fail("Asset dependency resolves to the asset root instead of a file.");
      return false;
    }

    const std::string key = lower(relativeCanonical.generic_string());
    auto found = entries_.find(key);
    if (found == entries_.end()) {
      AssetDependency dependency;
      dependency.sourcePath = canonical;
      dependency.relativePath = relativeCanonical;
      dependency.kind = kind;
      entries_.emplace(key, output_.dependencies.size());
      output_.dependencies.push_back(std::move(dependency));
      queue_.push_back(canonical);
    } else {
      // Keep the most informative classification when the same dependency is
      // discovered through multiple import routes.
      auto& existing = output_.dependencies[found->second];
      if (existing.kind == AssetDependencyKind::ExternalResource &&
          kind != AssetDependencyKind::ExternalResource) existing.kind = kind;
    }
    canonicalOut = canonical;
    return true;
  }

  bool addUri(const std::filesystem::path& baseDirectory,
              const std::string& uri,
              AssetDependencyKind kind) {
    std::filesystem::path relative;
    std::string decodeError;
    if (!decodeLocalUri(uri, relative, &decodeError)) {
      if (isDataUri(uri)) return true;
      fail(decodeError.empty() ? "Could not decode asset URI: " + uri : decodeError);
      return false;
    }
    std::filesystem::path resolved;
    return addFile(baseDirectory / relative, kind, resolved);
  }

  bool processGltf(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
      fail("Could not read glTF document: " + path.string());
      return false;
    }
    Json document;
    try {
      input >> document;
    } catch (const std::exception& exception) {
      fail("Invalid glTF JSON in " + path.string() + ": " + exception.what());
      return false;
    }
    if (!document.is_object()) {
      fail("glTF document root must be a JSON object: " + path.string());
      return false;
    }
    const auto resolveArray = [&](const char* key, AssetDependencyKind kind) {
      if (!document.contains(key)) return true;
      if (!document[key].is_array()) {
        fail(std::string("glTF field '") + key + "' must be an array.");
        return false;
      }
      for (const auto& entry : document[key]) {
        if (!entry.is_object() || !entry.contains("uri")) continue;
        if (!entry["uri"].is_string()) {
          fail(std::string("glTF field '") + key + "' contains a non-string URI.");
          return false;
        }
        if (!addUri(path.parent_path(), entry["uri"].get<std::string>(), kind)) return false;
      }
      return true;
    };
    return resolveArray("buffers", AssetDependencyKind::Buffer) &&
           resolveArray("images", AssetDependencyKind::Texture);
  }

  bool processObj(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input) {
      fail("Could not read OBJ file: " + path.string());
      return false;
    }
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line)) {
      ++lineNumber;
      const auto first = line.find_first_not_of(" \t");
      if (first == std::string::npos || line[first] == '#') continue;
      const auto split = line.find_first_of(" \t", first);
      const std::string directive = lower(line.substr(first, split == std::string::npos
        ? std::string::npos : split - first));
      if (directive != "mtllib") continue;
      const std::string authored = split == std::string::npos ? std::string{} : trim(line.substr(split + 1U));
      std::vector<std::string> libraries;
      if (!tokenizeQuoted(authored, libraries)) {
        fail("OBJ mtllib directive contains an unterminated quoted path at line " +
             std::to_string(lineNumber));
        return false;
      }
      if (libraries.empty()) {
        fail("OBJ mtllib directive has no path at line " + std::to_string(lineNumber));
        return false;
      }
      for (const auto& library : libraries) {
        std::filesystem::path ignored;
        if (!addUri(path.parent_path(), library, AssetDependencyKind::MaterialLibrary)) return false;
      }
    }
    if (!input.eof() && input.fail()) {
      fail("I/O error while reading OBJ material references: " + path.string());
      return false;
    }
    return true;
  }

  bool processMtl(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input) {
      fail("Could not read material library: " + path.string());
      return false;
    }
    static const std::set<std::string> textureDirectives{
      "map_ka", "map_kd", "map_ks", "map_ke", "map_ns", "map_d",
      "map_bump", "map_pr", "map_pm", "map_ps", "map_ao", "map_an",
      "map_norm", "bump", "norm", "disp", "decal", "refl"
    };
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line)) {
      ++lineNumber;
      const auto first = line.find_first_not_of(" \t");
      if (first == std::string::npos || line[first] == '#') continue;
      const auto split = line.find_first_of(" \t", first);
      const std::string directive = lower(line.substr(first, split == std::string::npos
        ? std::string::npos : split - first));
      if (!textureDirectives.contains(directive)) continue;
      std::vector<std::string> tokens;
      if (!tokenizeQuoted(split == std::string::npos ? std::string{} : line.substr(split + 1U),
                          tokens)) {
        fail("MTL texture directive contains an unterminated quoted path at line " +
             std::to_string(lineNumber));
        return false;
      }
      const std::string authored = materialMapPath(tokens);
      if (authored.empty()) {
        fail("MTL texture directive has no path at line " + std::to_string(lineNumber));
        return false;
      }
      std::filesystem::path ignored;
      if (!addUri(path.parent_path(), authored, AssetDependencyKind::Texture)) return false;
    }
    if (!input.eof() && input.fail()) {
      fail("I/O error while reading MTL texture references: " + path.string());
      return false;
    }
    return true;
  }

  bool processAssimpTextures(const std::filesystem::path& modelFile) {
    // OBJ's MTL map paths are relative to the material-library file, not
    // consistently to the OBJ file. processObj/processMtl resolve that chain
    // with the correct base directory, so do not reinterpret it through Assimp.
    const std::string extension = lower(modelFile.extension().string());
    // The dedicated glTF JSON parser below resolves every external buffer and
    // image URI directly from the document. Avoid a second interpretation of
    // the same URIs by Assimp, which may normalize paths differently per build.
    if (extension == ".obj" || extension == ".gltf") return true;
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(modelFile.string(), aiProcess_ValidateDataStructure);
    if (!scene || !scene->mRootNode || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE)) {
      return true; // Format-specific parsers above still provide their own validation.
    }

    static constexpr aiTextureType textureTypes[]{
      aiTextureType_DIFFUSE, aiTextureType_SPECULAR, aiTextureType_AMBIENT,
      aiTextureType_EMISSIVE, aiTextureType_HEIGHT, aiTextureType_NORMALS,
      aiTextureType_SHININESS, aiTextureType_OPACITY, aiTextureType_DISPLACEMENT,
      aiTextureType_LIGHTMAP, aiTextureType_REFLECTION, aiTextureType_BASE_COLOR,
      aiTextureType_NORMAL_CAMERA, aiTextureType_EMISSION_COLOR,
      aiTextureType_METALNESS, aiTextureType_DIFFUSE_ROUGHNESS,
      aiTextureType_AMBIENT_OCCLUSION
    };
    for (unsigned int materialIndex = 0; materialIndex < scene->mNumMaterials; ++materialIndex) {
      const aiMaterial* material = scene->mMaterials[materialIndex];
      if (!material) continue;
      for (const aiTextureType type : textureTypes) {
        for (unsigned int textureIndex = 0;
             textureIndex < material->GetTextureCount(type); ++textureIndex) {
          aiString textureName;
          if (material->GetTexture(type, textureIndex, &textureName) != AI_SUCCESS) continue;
          const std::string authored = textureName.C_Str();
          if (authored.empty() || authored[0] == '*') continue;
          std::filesystem::path ignored;
          if (!addUri(modelFile.parent_path(), authored, AssetDependencyKind::Texture)) return false;
        }
      }
    }
    return true;
  }

  bool drain() {
    for (std::size_t index = 0; index < queue_.size(); ++index) {
      // Scanning a file can append newly discovered dependencies to queue_.
      // Copy the current path before dispatch so vector growth cannot
      // invalidate a reference held by processGltf/processObj/processMtl.
      const std::filesystem::path file = queue_[index];
      const std::string extension = lower(file.extension().string());
      if (extension == ".gltf") {
        if (!processGltf(file)) return false;
      } else if (extension == ".obj") {
        if (!processObj(file)) return false;
      } else if (extension == ".mtl") {
        if (!processMtl(file)) return false;
      }
    }
    return true;
  }

  void fail(std::string message) {
    if (error_) *error_ = std::move(message);
    failed_ = true;
  }

  [[nodiscard]] bool failed() const { return failed_; }

  const std::filesystem::path& root() const { return root_; }

private:
  std::filesystem::path root_;
  AssetDependencyReport& output_;
  std::string* error_{nullptr};
  bool failed_{false};
  std::unordered_map<std::string, std::size_t> entries_;
  std::vector<std::filesystem::path> queue_;
};

} // namespace

bool AssetDependencyResolver::resolve(const std::filesystem::path& modelFile,
                                      const std::filesystem::path& assetRoot,
                                      AssetDependencyReport& report,
                                      std::string* error) const {
  if (error) error->clear();
  try {
    std::error_code ec;
    const auto absoluteRoot = std::filesystem::absolute(assetRoot, ec).lexically_normal();
    if (ec) throw std::runtime_error("Could not resolve asset root: " + ec.message());
    const auto rootStatus = std::filesystem::symlink_status(absoluteRoot, ec);
    if (ec || std::filesystem::is_symlink(rootStatus) ||
        !std::filesystem::is_directory(rootStatus)) {
      throw std::runtime_error("Asset root must be an existing directory and cannot be a symbolic link.");
    }
    const auto canonicalRoot = std::filesystem::canonical(absoluteRoot, ec);
    if (ec) throw std::runtime_error("Could not canonicalize asset root: " + ec.message());

    const auto modelCandidate = modelFile.is_absolute()
      ? std::filesystem::absolute(modelFile, ec).lexically_normal()
      : (absoluteRoot / modelFile).lexically_normal();
    if (ec) throw std::runtime_error("Could not resolve model path: " + ec.message());
    const auto relativeModel = modelCandidate.lexically_relative(absoluteRoot);
    if (relativeModel.empty() || *relativeModel.begin() == "..") {
      throw std::runtime_error("Model source is outside the selected asset root.");
    }

    // Reject symlinks in the user-selected model path before canonicalizing it.
    auto cursor = absoluteRoot;
    for (const auto& component : relativeModel) {
      cursor /= component;
      const auto status = std::filesystem::symlink_status(cursor, ec);
      if (ec) throw std::runtime_error("Could not inspect model path: " + ec.message());
      if (std::filesystem::is_symlink(status)) {
        throw std::runtime_error("Model source path contains a symbolic link: " + cursor.string());
      }
    }

    const auto canonicalModel = std::filesystem::canonical(modelCandidate, ec);
    if (ec || !std::filesystem::is_regular_file(canonicalModel, ec) || ec) {
      throw std::runtime_error("Model source must be an existing regular file.");
    }
    if (!isWithin(canonicalRoot, canonicalModel)) {
      throw std::runtime_error("Resolved model source is outside the selected asset root.");
    }

    report = {};
    report.assetRoot = canonicalRoot;
    report.modelPath = canonicalModel;

    ResolverState state(canonicalRoot, report, error);
    std::filesystem::path ignored;
    if (!state.addFile(canonicalModel, AssetDependencyKind::Model, ignored)) {
      if (error && error->empty()) *error = "Could not register the selected model in the asset dependency graph.";
      return false;
    }
    if (!state.processAssimpTextures(canonicalModel)) {
      if (error && error->empty()) *error = "Assimp dependency scanning stopped without reporting a reason.";
      return false;
    }
    if (!state.drain()) {
      if (error && error->empty()) *error = "Format-specific dependency scanning stopped without reporting a reason.";
      return false;
    }
    if (state.failed()) {
      if (error && error->empty()) *error = "Asset dependency scanning failed without a diagnostic message.";
      return false;
    }

    std::sort(report.dependencies.begin(), report.dependencies.end(),
      [](const AssetDependency& left, const AssetDependency& right) {
        return left.relativePath.generic_string() < right.relativePath.generic_string();
      });
    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

bool AssetDependencyResolver::cookModel(
    const std::filesystem::path& modelFile,
    const std::filesystem::path& assetRoot,
    const std::filesystem::path& outputRoot,
    const std::filesystem::path& relativeDestination,
    CookedAssetPackage& package,
    AssetDependencyReport* report,
    std::string* error) const {
  AssetDependencyReport resolved;
  if (!resolve(modelFile, assetRoot, resolved, error)) return false;

  try {
    std::error_code ec;
    const auto tempBase = std::filesystem::temp_directory_path(ec);
    if (ec) throw std::runtime_error("Could not access the temporary directory: " + ec.message());
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto stage = tempBase /
      ("rage_asset_stage_" + std::to_string(stamp) + "_" +
       std::to_string(g_stageCounter.fetch_add(1, std::memory_order_relaxed)));
    if (!std::filesystem::create_directories(stage, ec) || ec) {
      throw std::runtime_error("Could not create temporary asset staging directory: " + ec.message());
    }

    struct StageCleanup {
      std::filesystem::path path;
      ~StageCleanup() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
      }
    } cleanup{stage};

    for (const auto& dependency : resolved.dependencies) {
      const auto target = stage / dependency.relativePath;
      std::filesystem::create_directories(target.parent_path(), ec);
      if (ec) throw std::runtime_error("Could not create staged asset directory: " + ec.message());
      std::filesystem::copy_file(dependency.sourcePath, target,
        std::filesystem::copy_options::overwrite_existing, ec);
      if (ec) throw std::runtime_error("Could not stage dependency " +
        dependency.relativePath.string() + ": " + ec.message());
    }

    AssetCooker cooker;
    if (!cooker.cookDirectory(stage, outputRoot, relativeDestination, package, error)) {
      return false;
    }
    // The staging directory is removed on return; expose the real source root.
    package.sourceRoot = resolved.assetRoot;
    if (report) *report = std::move(resolved);
    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

} // namespace rage
