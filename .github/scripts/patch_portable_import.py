from pathlib import Path
import sys

root = Path(sys.argv[1]).resolve()


def replace_once(path: Path, old: str, new: str, description: str) -> None:
    text = path.read_text(encoding="utf-8")
    count = text.count(old)
    if count != 1:
        raise SystemExit(f"{description}: expected one match in {path}, found {count}")
    path.write_text(text.replace(old, new, 1), encoding="utf-8")


resolver = root / "src/assets/AssetDependencyResolver.cpp"
replace_once(
    resolver,
    r'''std::vector<std::string> tokenizeQuoted(const std::string& line) {
  std::vector<std::string> tokens;
  std::string token;
  char quote = 0;
  bool escaped = false;
  for (char ch : line) {
    if (escaped) {
      token.push_back(ch);
      escaped = false;
      continue;
    }
    if (ch == '\\' && quote != 0) {
      escaped = true;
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
  if (escaped) token.push_back('\\');
  if (!token.empty()) tokens.push_back(std::move(token));
  return tokens;
}''',
    r'''bool tokenizeQuoted(const std::string& line,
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
}''',
    "Windows-safe quoted path tokenizer",
)

replace_once(
    resolver,
    '''      const auto libraries = tokenizeQuoted(authored);
      if (libraries.empty()) {''',
    '''      std::vector<std::string> libraries;
      if (!tokenizeQuoted(authored, libraries)) {
        fail("OBJ mtllib directive contains an unterminated quoted path at line " +
             std::to_string(lineNumber));
        return false;
      }
      if (libraries.empty()) {''',
    "OBJ tokenizer call",
)

replace_once(
    resolver,
    '''      const auto tokens = tokenizeQuoted(split == std::string::npos ? std::string{} : line.substr(split + 1U));
      const std::string authored = materialMapPath(tokens);''',
    '''      std::vector<std::string> tokens;
      if (!tokenizeQuoted(split == std::string::npos ? std::string{} : line.substr(split + 1U),
                          tokens)) {
        fail("MTL texture directive contains an unterminated quoted path at line " +
             std::to_string(lineNumber));
        return false;
      }
      const std::string authored = materialMapPath(tokens);''',
    "MTL tokenizer call",
)

resolver_tests = root / "tests/AssetDependencyResolverTests.cpp"
replace_once(
    resolver_tests,
    '''      "map_Kd -s 1 1 1 \\"../Textures/crate diffuse.png\\"\\n"
      "bump -bm 0.6 ../Textures/crate_normal.png\\n");
    writeText(assets / "Textures" / "crate diffuse.png", "diffuse");
    writeText(assets / "Textures" / "crate_normal.png", "normal");''',
    '''      "map_Kd -s 1 1 1 \\"../Textures/crate diffuse.png\\"\\n"
      "bump -bm 0.6 ../Textures/crate_normal.png\\n"
      "map_Kd -clamp on \\"..\\\\Textures\\\\windows_albedo.png\\"\\n");
    writeText(assets / "Textures" / "crate diffuse.png", "diffuse");
    writeText(assets / "Textures" / "crate_normal.png", "normal");
    writeText(assets / "Textures" / "windows_albedo.png", "windows-path-texture");''',
    "Windows backslash MTL fixture",
)
replace_once(
    resolver_tests,
    '''    require(hasDependency(objReport, "Textures/crate_normal.png",
                          rage::AssetDependencyKind::Texture),
            "MTL bump texture must be discovered.");''',
    '''    require(hasDependency(objReport, "Textures/crate_normal.png",
                          rage::AssetDependencyKind::Texture),
            "MTL bump texture must be discovered.");
    require(hasDependency(objReport, "Textures/windows_albedo.png",
                          rage::AssetDependencyKind::Texture),
            "Quoted Windows-style MTL paths must preserve backslash separators.");''',
    "Windows backslash MTL dependency assertion",
)
replace_once(
    resolver_tests,
    '''    require(package.files.size() == 4U,
            "Cooked OBJ package must contain model, MTL and both textures.");''',
    '''    require(package.files.size() == 5U,
            "Cooked OBJ package must contain model, MTL and all three textures.");''',
    "OBJ package count assertion",
)
replace_once(
    resolver_tests,
    '''    require(fs::exists(package.destinationRoot / "Textures/crate diffuse.png") &&
            fs::exists(package.destinationRoot / "Textures/crate_normal.png"),
            "Cooked package must include referenced texture files.");''',
    '''    require(fs::exists(package.destinationRoot / "Textures/crate diffuse.png") &&
            fs::exists(package.destinationRoot / "Textures/crate_normal.png") &&
            fs::exists(package.destinationRoot / "Textures/windows_albedo.png"),
            "Cooked package must include every referenced texture file.");''',
    "OBJ package texture assertion",
)

cooker = root / "src/assets/AssetCooker.cpp"
replace_once(
    cooker,
    '''#include <algorithm>
#include <array>''',
    '''#include <algorithm>
#include <array>
#include <cctype>''',
    "AssetCooker cctype include",
)
replace_once(
    cooker,
    '''bool safeRelativePath(const std::filesystem::path& path) {
  if (path.empty() || path.is_absolute() || path.has_root_name() ||
      path.has_root_directory()) return false;
  for (const auto& component : path) {
    if (component == "..") return false;
  }
  const auto normalized = path.lexically_normal();
  return !normalized.empty() && normalized != ".";
}
''',
    '''bool safeRelativePath(const std::filesystem::path& path) {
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
''',
    "AssetCooker normalized path-key helper",
)
replace_once(
    cooker,
    '''    std::filesystem::create_directories(destination, ec);
    if (ec) throw std::runtime_error("Could not create asset package directory: " + ec.message());
    if (hasSymlink(destination, error)) {
      throw std::runtime_error(error && !error->empty() ? *error : "Asset package destination contains a symbolic link.");
    }
''',
    '''    ec.clear();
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
''',
    "Deterministic package destination replacement",
)
replace_once(
    cooker,
    '''bool AssetCooker::validatePackage(const std::filesystem::path& packageRoot,
                                  std::string* error) const {
  try {''',
    '''bool AssetCooker::validatePackage(const std::filesystem::path& packageRoot,
                                  std::string* error) const {
  if (error) error->clear();
  try {''',
    "AssetCooker validation diagnostic reset",
)
replace_once(
    cooker,
    '''      if (!uniquePaths.insert(relative.generic_string()).second) {
        throw std::runtime_error("Asset package manifest contains a duplicate path.");
      }''',
    '''      if (!uniquePaths.insert(normalizedPathKey(relative)).second) {
        throw std::runtime_error("Asset package manifest contains a duplicate path.");
      }''',
    "Case-insensitive manifest duplicate detection",
)
replace_once(
    cooker,
    '''    }

    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

} // namespace rage''',
    '''    }

    // A portable package is an exact file set: unlisted leftovers must not
    // silently survive a re-cook or become undeclared runtime dependencies.
    for (std::filesystem::recursive_directory_iterator it(packageRoot), end;
         it != end; it.increment(ec)) {
      if (ec) throw std::runtime_error("Could not enumerate asset package: " + ec.message());
      const auto status = it->symlink_status(ec);
      if (ec) throw std::runtime_error("Could not inspect packaged asset: " + ec.message());
      if (std::filesystem::is_directory(status)) continue;
      if (!std::filesystem::is_regular_file(status)) {
        throw std::runtime_error("Asset package contains a non-regular file: " + it->path().string());
      }
      const auto relative = it->path().lexically_relative(packageRoot);
      if (relative == kManifestName) continue;
      if (!uniquePaths.contains(normalizedPathKey(relative))) {
        throw std::runtime_error("Asset package contains an unlisted file: " + relative.string());
      }
    }
    if (ec) throw std::runtime_error("Could not enumerate asset package: " + ec.message());

    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

} // namespace rage''',
    "Reject unlisted package files",
)

foundation_tests = root / "tests/EngineFoundationTests.cpp"
replace_once(
    foundation_tests,
    '''  CHECK(cooker.validatePackage(package.destinationRoot, &error));
  CHECK(!cooker.cookDirectory(sourceAssets, output, "../escape",
                              package, &error));

  {
    std::ofstream corrupt(package.destinationRoot / "textures" / "albedo.png",''',
    '''  CHECK(cooker.validatePackage(package.destinationRoot, &error));
  CHECK(!cooker.cookDirectory(sourceAssets, output, "../escape",
                              package, &error));

  const auto staleFile = package.destinationRoot / "stale.bin";
  {
    std::ofstream stale(staleFile, std::ios::binary);
    stale << "not-in-manifest";
  }
  CHECK(!cooker.validatePackage(package.destinationRoot, &error));
  CHECK(error.find("unlisted") != std::string::npos);
  CHECK(cooker.cookDirectory(sourceAssets, output, "portable/project-assets",
                             package, &error));
  CHECK(!std::filesystem::exists(staleFile));
  CHECK(cooker.validatePackage(package.destinationRoot, &error));

  {
    std::ofstream corrupt(package.destinationRoot / "textures" / "albedo.png",''',
    "Stale package regression test",
)

cmake = root / "CMakeLists.txt"
replace_once(
    cmake,
    "project(RAGEEngine VERSION 0.21.0 LANGUAGES C CXX)",
    "project(RAGEEngine VERSION 0.22.0 LANGUAGES C CXX)",
    "CMake project version",
)

print("Applied RAGE PC 0.22 portability hardening patches.")
