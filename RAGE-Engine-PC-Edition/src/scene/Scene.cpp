#include "scene/Scene.hpp"
#include "scene/PrimitiveMeshes.hpp"

#include <nlohmann/json.hpp>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/material.h>
#include <assimp/pbrmaterial.h>

#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <cctype>
#include <unordered_map>
#include <array>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/quaternion.hpp>

namespace rage {
namespace {

using Json = nlohmann::json;

std::string storeSceneRelativePath(const std::string& authored,
                                   const std::filesystem::path& sceneFile) {
  if (authored.empty() || authored.rfind("builtin://", 0) == 0 ||
      authored.rfind("@scene/", 0) == 0) return authored;
  const std::filesystem::path assetPath = std::filesystem::u8path(authored);
  if (!assetPath.is_absolute()) return authored;

  std::error_code ec;
  auto sceneDirectory = sceneFile.parent_path();
  if (sceneDirectory.empty()) sceneDirectory = std::filesystem::current_path(ec);
  if (ec) return authored;
  sceneDirectory = std::filesystem::absolute(sceneDirectory, ec).lexically_normal();
  if (ec) return authored;
  const auto absoluteAsset = std::filesystem::absolute(assetPath, ec).lexically_normal();
  if (ec) return authored;
  const auto relative = absoluteAsset.lexically_relative(sceneDirectory);
  if (relative.empty()) return authored;
  return "@scene/" + relative.generic_string();
}

std::string resolveSceneRelativePath(const std::string& stored,
                                     const std::filesystem::path& sceneFile,
                                     int version) {
  constexpr std::size_t markerLength = 7U;
  if (version < 9 || stored.rfind("@scene/", 0) != 0) return stored;
  const auto relative = std::filesystem::u8path(stored.substr(markerLength));
  if (relative.is_absolute() || relative.has_root_name() || relative.has_root_directory()) {
    throw std::runtime_error("Scene-relative asset reference must be a relative path.");
  }
  std::error_code ec;
  auto sceneDirectory = sceneFile.parent_path();
  if (sceneDirectory.empty()) sceneDirectory = std::filesystem::current_path(ec);
  if (ec) throw std::runtime_error("Could not resolve scene directory: " + ec.message());
  sceneDirectory = std::filesystem::absolute(sceneDirectory, ec).lexically_normal();
  if (ec) throw std::runtime_error("Could not resolve scene directory: " + ec.message());
  return (sceneDirectory / relative).lexically_normal().string();
}

Json toJson(const glm::vec3& value) {
  return Json::array({value.x, value.y, value.z});
}

glm::vec3 fromJson(const Json& value, const glm::vec3& fallback) {
  if (!value.is_array() || value.size() != 3) return fallback;
  return {value[0].get<float>(), value[1].get<float>(), value[2].get<float>()};
}

Json toJson(const glm::vec4& value) {
  return Json::array({value.x, value.y, value.z, value.w});
}

glm::vec4 fromJson(const Json& value, const glm::vec4& fallback) {
  if (!value.is_array() || value.size() != 4) return fallback;
  return {value[0].get<float>(), value[1].get<float>(),
          value[2].get<float>(), value[3].get<float>()};
}

EntityKind parseKind(const Json& value) {
  const int raw = value.get<int>();
  if (raw < 0 || raw > 3) throw std::runtime_error("Unknown entity kind.");
  return static_cast<EntityKind>(raw);
}

int resolveObjIndex(const std::string& token, std::size_t count, const char* label) {
  if (token.empty()) return -1;
  const int raw = std::stoi(token);
  if (raw == 0) throw std::runtime_error(std::string("OBJ ") + label + " index cannot be zero.");
  const long long resolved = raw > 0
    ? static_cast<long long>(raw) - 1LL
    : static_cast<long long>(count) + static_cast<long long>(raw);
  if (resolved < 0 || resolved >= static_cast<long long>(count)) {
    throw std::runtime_error(std::string("OBJ ") + label + " index is out of range.");
  }
  return static_cast<int>(resolved);
}

struct ObjFaceVertex {
  int position{-1};
  int texCoord{-1};
  int normal{-1};
};

ObjFaceVertex parseObjFaceVertex(const std::string& token,
                                 std::size_t positionCount,
                                 std::size_t texCoordCount,
                                 std::size_t normalCount) {
  const std::size_t firstSlash = token.find('/');
  const std::size_t secondSlash = firstSlash == std::string::npos
    ? std::string::npos : token.find('/', firstSlash + 1);
  const std::string positionToken = token.substr(0, firstSlash);
  std::string texCoordToken;
  std::string normalToken;
  if (firstSlash != std::string::npos) {
    const std::size_t texCoordEnd = secondSlash == std::string::npos ? token.size() : secondSlash;
    texCoordToken = token.substr(firstSlash + 1, texCoordEnd - firstSlash - 1);
  }
  if (secondSlash != std::string::npos) normalToken = token.substr(secondSlash + 1);
  ObjFaceVertex result;
  result.position = resolveObjIndex(positionToken, positionCount, "position");
  if (result.position < 0) {
    throw std::runtime_error("OBJ face vertex is missing its position index.");
  }
  if (!texCoordToken.empty()) {
    result.texCoord = resolveObjIndex(texCoordToken, texCoordCount, "texture coordinate");
  }
  if (!normalToken.empty()) result.normal = resolveObjIndex(normalToken, normalCount, "normal");
  return result;
}

std::shared_ptr<MeshGeometry> loadObjGeometry(const std::filesystem::path& path) {
  std::ifstream file(path);
  if (!file.is_open()) {
    throw std::runtime_error("Could not open OBJ model: " + path.string());
  }

  std::vector<glm::vec3> positions;
  std::vector<glm::vec2> texCoords;
  std::vector<glm::vec3> normals;
  auto geometry = std::make_shared<MeshGeometry>();
  std::string line;
  std::size_t lineNumber = 0;

  while (std::getline(file, line)) {
    ++lineNumber;
    std::istringstream stream(line);
    std::string directive;
    stream >> directive;
    if (directive.empty() || directive[0] == '#') continue;

    if (directive == "v") {
      glm::vec3 position{0.0F};
      if (!(stream >> position.x >> position.y >> position.z)) {
        throw std::runtime_error("Malformed OBJ vertex at line " + std::to_string(lineNumber) + ".");
      }
      positions.push_back(position);
      continue;
    }

    if (directive == "vt") {
      glm::vec2 texCoord{0.0F};
      if (!(stream >> texCoord.x >> texCoord.y)) {
        throw std::runtime_error("Malformed OBJ texture coordinate at line " +
                                 std::to_string(lineNumber) + ".");
      }
      texCoords.push_back(texCoord);
      continue;
    }

    if (directive == "vn") {
      glm::vec3 normal{0.0F, 1.0F, 0.0F};
      if (!(stream >> normal.x >> normal.y >> normal.z)) {
        throw std::runtime_error("Malformed OBJ normal at line " + std::to_string(lineNumber) + ".");
      }
      const float magnitude = glm::length(normal);
      normals.push_back(magnitude > 0.000001F ? normal / magnitude : glm::vec3(0, 1, 0));
      continue;
    }

    if (directive != "f") continue;

    std::vector<ObjFaceVertex> face;
    std::string token;
    while (stream >> token) {
      if (!token.empty() && token[0] == '#') break;
      face.push_back(parseObjFaceVertex(token, positions.size(), texCoords.size(), normals.size()));
    }
    if (face.size() < 3) {
      throw std::runtime_error("OBJ face has fewer than three vertices at line " +
                               std::to_string(lineNumber) + ".");
    }

    // Fan triangulation supports convex polygon faces without requiring an external importer.
    for (std::size_t corner = 1; corner + 1 < face.size(); ++corner) {
      const std::array<ObjFaceVertex, 3> triangle{
        face[0], face[corner], face[corner + 1]
      };
      const glm::vec3& a = positions[static_cast<std::size_t>(triangle[0].position)];
      const glm::vec3& b = positions[static_cast<std::size_t>(triangle[1].position)];
      const glm::vec3& c = positions[static_cast<std::size_t>(triangle[2].position)];
      glm::vec3 faceNormal = glm::cross(b - a, c - a);
      const float normalLength = glm::length(faceNormal);
      faceNormal = normalLength > 0.000001F
        ? faceNormal / normalLength : glm::vec3(0.0F, 1.0F, 0.0F);
      const auto objUv = [&texCoords](const ObjFaceVertex& vertex) {
        return vertex.texCoord >= 0
          ? glm::vec2(texCoords[static_cast<std::size_t>(vertex.texCoord)].x,
                      1.0F - texCoords[static_cast<std::size_t>(vertex.texCoord)].y)
          : glm::vec2(0.0F);
      };
      const glm::vec2 uv0 = objUv(triangle[0]);
      const glm::vec2 uv1 = objUv(triangle[1]);
      const glm::vec2 uv2 = objUv(triangle[2]);
      const glm::vec3 edge1 = b - a;
      const glm::vec3 edge2 = c - a;
      const glm::vec2 deltaUv1 = uv1 - uv0;
      const glm::vec2 deltaUv2 = uv2 - uv0;
      const float uvDeterminant = deltaUv1.x * deltaUv2.y - deltaUv1.y * deltaUv2.x;
      glm::vec3 triangleTangent{0.0F};
      glm::vec3 triangleBitangent{0.0F};
      if (std::abs(uvDeterminant) > 1.0e-8F) {
        const float inverseDeterminant = 1.0F / uvDeterminant;
        triangleTangent = (edge1 * deltaUv2.y - edge2 * deltaUv1.y) * inverseDeterminant;
        triangleBitangent = (edge2 * deltaUv1.x - edge1 * deltaUv2.x) * inverseDeterminant;
      }

      if (geometry->vertices.size() > 4'000'000U) {
        throw std::runtime_error("OBJ model exceeds the current 4-million-vertex import limit.");
      }
      const std::uint32_t base = static_cast<std::uint32_t>(geometry->vertices.size());
      for (const auto& vertex : triangle) {
        const glm::vec3 normal = vertex.normal >= 0
          ? normals[static_cast<std::size_t>(vertex.normal)] : faceNormal;
        const glm::vec2 uv = objUv(vertex);
        glm::vec3 tangent = triangleTangent - normal * glm::dot(normal, triangleTangent);
        if (glm::dot(tangent, tangent) < 1.0e-10F) {
          const glm::vec3 helperAxis = std::abs(normal.y) < 0.99F
            ? glm::vec3(0.0F, 1.0F, 0.0F) : glm::vec3(1.0F, 0.0F, 0.0F);
          tangent = glm::cross(helperAxis, normal);
        }
        const float tangentLength = glm::length(tangent);
        tangent = tangentLength > 1.0e-6F ? tangent / tangentLength
                                          : glm::vec3(1.0F, 0.0F, 0.0F);
        const float handedness = glm::dot(glm::cross(normal, tangent), triangleBitangent) < 0.0F
          ? -1.0F : 1.0F;
        geometry->vertices.push_back({
          positions[static_cast<std::size_t>(vertex.position)],
          glm::vec3(0.78F, 0.80F, 0.86F),
          normal, uv, glm::vec4(tangent, handedness)
        });
      }
      geometry->indices.push_back(base);
      geometry->indices.push_back(base + 1U);
      geometry->indices.push_back(base + 2U);
    }
  }

  if (!file.eof() && file.fail()) {
    throw std::runtime_error("I/O error while reading OBJ model: " + path.string());
  }
  if (geometry->vertices.empty() || geometry->indices.empty()) {
    throw std::runtime_error("OBJ model contains no triangulated faces: " + path.string());
  }

  const float maximum = std::numeric_limits<float>::max();
  geometry->boundsMin = glm::vec3(maximum);
  geometry->boundsMax = glm::vec3(-maximum);
  for (const auto& vertex : geometry->vertices) {
    geometry->boundsMin = glm::min(geometry->boundsMin, vertex.position);
    geometry->boundsMax = glm::max(geometry->boundsMax, vertex.position);
  }
  return geometry;
}

std::vector<float> parseVrmlNumberList(const std::string& text) {
  std::vector<float> values;
  const char* cursor = text.c_str();
  const char* end = cursor + text.size();
  while (cursor < end) {
    char* parsedEnd = nullptr;
    const float value = std::strtof(cursor, &parsedEnd);
    if (parsedEnd != cursor) {
      if (std::isfinite(value)) values.push_back(value);
      cursor = parsedEnd;
    } else {
      ++cursor;
    }
  }
  return values;
}

std::optional<std::string> vrmlArrayField(const std::string& source, const std::string& field) {
  const auto fieldPosition = source.find(field);
  if (fieldPosition == std::string::npos) return std::nullopt;
  const auto open = source.find('[', fieldPosition + field.size());
  if (open == std::string::npos) return std::nullopt;
  const auto close = source.find(']', open + 1);
  if (close == std::string::npos) return std::nullopt;
  return source.substr(open + 1, close - open - 1);
}

bool importVrml97IntoScene(Scene& scene, const std::filesystem::path& path,
                           std::string* error) {
  const SceneSnapshot before = scene.snapshot();
  try {
    const auto fileSize = std::filesystem::file_size(path);
    if (fileSize == 0 || fileSize > 128ULL * 1024ULL * 1024ULL)
      throw std::runtime_error("VRML file must be between 1 byte and 128 MiB.");
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Could not open VRML file.");
    const std::string source((std::istreambuf_iterator<char>(input)),
                             std::istreambuf_iterator<char>());
    if (source.find("#VRML") == std::string::npos &&
        source.find("#X3D") == std::string::npos)
      throw std::runtime_error("The selected file is not an ASCII VRML97/X3D Classic document.");

    Entity& modelRoot = scene.createEntity(path.stem().string(), EntityKind::Empty);
    const std::uint64_t rootId = modelRoot.id;
    std::size_t cursor = 0;
    std::uint32_t meshNumber = 0;
    while ((cursor = source.find("IndexedFaceSet", cursor)) != std::string::npos) {
      const auto open = source.find('{', cursor);
      if (open == std::string::npos) break;
      std::size_t close = open + 1;
      int depth = 1;
      bool quoted = false;
      for (; close < source.size() && depth > 0; ++close) {
        const char ch = source[close];
        if (ch == '"') quoted = !quoted;
        if (quoted) continue;
        if (ch == '{') ++depth;
        else if (ch == '}') --depth;
      }
      if (depth != 0) throw std::runtime_error("VRML IndexedFaceSet has an unterminated node.");
      const std::string node = source.substr(open + 1, close - open - 2);
      cursor = close;

      const auto pointText = vrmlArrayField(node, "point");
      const auto indexText = vrmlArrayField(node, "coordIndex");
      if (!pointText || !indexText) continue;
      const auto positions = parseVrmlNumberList(*pointText);
      const auto indices = parseVrmlNumberList(*indexText);
      if (positions.size() < 9U || positions.size() % 3U != 0U || indices.size() < 3U) continue;

      auto geometry = std::make_shared<MeshGeometry>();
      const std::size_t vertexCount = positions.size() / 3U;
      if (vertexCount > 4'000'000U) throw std::runtime_error("VRML mesh exceeds the 4-million-vertex limit.");
      geometry->vertices.resize(vertexCount);
      geometry->boundsMin = glm::vec3(std::numeric_limits<float>::max());
      geometry->boundsMax = glm::vec3(std::numeric_limits<float>::lowest());
      for (std::size_t index = 0; index < vertexCount; ++index) {
        const glm::vec3 position{positions[index*3],positions[index*3+1],positions[index*3+2]};
        geometry->vertices[index].position = position;
        geometry->vertices[index].normal = glm::vec3(0.0F);
        geometry->vertices[index].texCoord = {
          position.x * 0.1F, position.z * 0.1F
        };
        geometry->boundsMin = glm::min(geometry->boundsMin, position);
        geometry->boundsMax = glm::max(geometry->boundsMax, position);
      }

      std::vector<std::uint32_t> polygon;
      const auto emitPolygon = [&]() {
        if (polygon.size() < 3U) { polygon.clear(); return; }
        for (std::size_t corner = 1; corner + 1 < polygon.size(); ++corner) {
          const std::uint32_t a = polygon[0], b = polygon[corner], c = polygon[corner+1];
          const glm::vec3 normal = glm::cross(
            geometry->vertices[b].position - geometry->vertices[a].position,
            geometry->vertices[c].position - geometry->vertices[a].position);
          if (glm::dot(normal, normal) < 1.0e-12F) continue;
          geometry->indices.insert(geometry->indices.end(), {a,b,c});
          geometry->vertices[a].normal += normal;
          geometry->vertices[b].normal += normal;
          geometry->vertices[c].normal += normal;
        }
        polygon.clear();
      };
      for (const float rawIndex : indices) {
        const int index = static_cast<int>(std::lround(rawIndex));
        if (index == -1) {
          emitPolygon();
          continue;
        }
        if (index < 0 || static_cast<std::size_t>(index) >= vertexCount)
          throw std::runtime_error("VRML coordIndex references a missing vertex.");
        polygon.push_back(static_cast<std::uint32_t>(index));
      }
      emitPolygon();
      if (geometry->indices.empty()) continue;
      for (auto& vertex : geometry->vertices) {
        const float length = glm::length(vertex.normal);
        vertex.normal = length > 1.0e-6F ? vertex.normal / length : glm::vec3(0,1,0);
      }

      Entity& meshEntity = scene.createEntity(
        "VRML Mesh " + std::to_string(meshNumber++), EntityKind::Mesh);
      meshEntity.meshRenderer->assetPath = std::filesystem::absolute(path).lexically_normal().string();
      meshEntity.meshRenderer->assetMeshIndex = meshNumber - 1U;
      meshEntity.meshRenderer->geometry = std::move(geometry);
      if (!scene.setParent(meshEntity.id, rootId, false))
        throw std::runtime_error("Could not attach VRML mesh to scene root.");

      if (meshEntity.material) {
        const auto diffuse = node.find("diffuseColor");
        if (diffuse != std::string::npos) {
          std::istringstream colorStream(node.substr(diffuse + std::string("diffuseColor").size()));
          glm::vec3 color;
          if (colorStream >> color.x >> color.y >> color.z)
            meshEntity.material->baseColor = {glm::clamp(color, glm::vec3(0.0F), glm::vec3(1.0F)), 1.0F};
        }
      }
    }
    if (meshNumber == 0) throw std::runtime_error(
      "VRML97 file contains no IndexedFaceSet triangle geometry supported by this importer.");
    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    scene.restore(before);
    if (error) *error = exception.what();
    return false;
  }
}

std::shared_ptr<MeshGeometry> loadVrml97MeshGeometry(
    const std::filesystem::path& path, std::uint32_t meshIndex) {
  const auto fileSize = std::filesystem::file_size(path);
  if (fileSize == 0 || fileSize > 128ULL * 1024ULL * 1024ULL)
    throw std::runtime_error("VRML file must be between 1 byte and 128 MiB.");
  std::ifstream input(path, std::ios::binary);
  if (!input) throw std::runtime_error("Could not open VRML file.");
  const std::string source((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  if (source.find("#VRML") == std::string::npos &&
      source.find("#X3D") == std::string::npos)
    throw std::runtime_error("The selected file is not an ASCII VRML97/X3D Classic document.");

  std::size_t cursor = 0;
  std::uint32_t currentMesh = 0;
  while ((cursor = source.find("IndexedFaceSet", cursor)) != std::string::npos) {
    const auto open = source.find('{', cursor);
    if (open == std::string::npos) break;
    std::size_t close = open + 1;
    int depth = 1;
    bool quoted = false;
    for (; close < source.size() && depth > 0; ++close) {
      const char ch = source[close];
      if (ch == '"') quoted = !quoted;
      if (quoted) continue;
      if (ch == '{') ++depth;
      else if (ch == '}') --depth;
    }
    if (depth != 0) throw std::runtime_error("VRML IndexedFaceSet has an unterminated node.");
    const std::string node = source.substr(open + 1, close - open - 2);
    cursor = close;
    const auto pointText = vrmlArrayField(node, "point");
    const auto indexText = vrmlArrayField(node, "coordIndex");
    if (!pointText || !indexText) continue;
    const auto positions = parseVrmlNumberList(*pointText);
    const auto indices = parseVrmlNumberList(*indexText);
    if (positions.size() < 9U || positions.size() % 3U != 0U || indices.size() < 3U) continue;
    if (currentMesh++ != meshIndex) continue;

    auto geometry = std::make_shared<MeshGeometry>();
    const std::size_t vertexCount = positions.size() / 3U;
    if (vertexCount > 4'000'000U)
      throw std::runtime_error("VRML mesh exceeds the 4-million-vertex limit.");
    geometry->vertices.resize(vertexCount);
    geometry->boundsMin = glm::vec3(std::numeric_limits<float>::max());
    geometry->boundsMax = glm::vec3(std::numeric_limits<float>::lowest());
    for (std::size_t index = 0; index < vertexCount; ++index) {
      const glm::vec3 position{positions[index*3],positions[index*3+1],positions[index*3+2]};
      geometry->vertices[index].position = position;
      geometry->vertices[index].normal = glm::vec3(0.0F);
      geometry->vertices[index].texCoord = {position.x * 0.1F, position.z * 0.1F};
      geometry->boundsMin = glm::min(geometry->boundsMin, position);
      geometry->boundsMax = glm::max(geometry->boundsMax, position);
    }
    std::vector<std::uint32_t> polygon;
    const auto emitPolygon = [&]() {
      if (polygon.size() < 3U) { polygon.clear(); return; }
      for (std::size_t corner = 1; corner + 1 < polygon.size(); ++corner) {
        const std::uint32_t a = polygon[0], b = polygon[corner], c = polygon[corner+1];
        const glm::vec3 normal = glm::cross(
          geometry->vertices[b].position - geometry->vertices[a].position,
          geometry->vertices[c].position - geometry->vertices[a].position);
        if (glm::dot(normal, normal) < 1.0e-12F) continue;
        geometry->indices.insert(geometry->indices.end(), {a,b,c});
        geometry->vertices[a].normal += normal;
        geometry->vertices[b].normal += normal;
        geometry->vertices[c].normal += normal;
      }
      polygon.clear();
    };
    for (const float rawIndex : indices) {
      const int index = static_cast<int>(std::lround(rawIndex));
      if (index == -1) { emitPolygon(); continue; }
      if (index < 0 || static_cast<std::size_t>(index) >= vertexCount)
        throw std::runtime_error("VRML coordIndex references a missing vertex.");
      polygon.push_back(static_cast<std::uint32_t>(index));
    }
    emitPolygon();
    if (geometry->indices.empty()) throw std::runtime_error("VRML IndexedFaceSet contains no triangles.");
    for (auto& vertex : geometry->vertices) {
      const float length = glm::length(vertex.normal);
      vertex.normal = length > 1.0e-6F ? vertex.normal / length : glm::vec3(0,1,0);
    }
    return geometry;
  }
  throw std::runtime_error("Could not find the requested VRML IndexedFaceSet geometry.");
}

std::shared_ptr<MeshGeometry> loadAssimpMeshGeometry(
    const std::filesystem::path& path, std::uint32_t meshIndex) {
  Assimp::Importer importer;
  constexpr unsigned int flags =
    aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_CalcTangentSpace |
    aiProcess_JoinIdenticalVertices | aiProcess_ImproveCacheLocality |
    aiProcess_ValidateDataStructure | aiProcess_FindInvalidData |
    aiProcess_SortByPType | aiProcess_LimitBoneWeights | aiProcess_FlipUVs;
  const aiScene* source = importer.ReadFile(path.string(), flags);
  if (!source || meshIndex >= source->mNumMeshes || !source->mMeshes[meshIndex]) {
    throw std::runtime_error("Could not reload imported mesh from " + path.string() +
                             ": " + importer.GetErrorString());
  }
  const aiMesh* mesh = source->mMeshes[meshIndex];
  if (!mesh->HasPositions() || mesh->mNumVertices == 0 ||
      mesh->mNumVertices > 4'000'000U) {
    throw std::runtime_error("Imported mesh has missing or unsupported vertex data.");
  }
  auto geometry = std::make_shared<MeshGeometry>();
  geometry->vertices.reserve(mesh->mNumVertices);
  const aiVector3D zero{0.0F, 0.0F, 0.0F};
  for (unsigned int index = 0; index < mesh->mNumVertices; ++index) {
    const aiVector3D& position = mesh->mVertices[index];
    const aiVector3D& normal = mesh->HasNormals() ? mesh->mNormals[index] : aiVector3D(0, 1, 0);
    const aiVector3D& uv = mesh->HasTextureCoords(0) ? mesh->mTextureCoords[0][index] : zero;
    const aiVector3D& tangent = mesh->HasTangentsAndBitangents() ? mesh->mTangents[index] : aiVector3D(1,0,0);
    float sign = 1.0F;
    if (mesh->HasTangentsAndBitangents()) {
      const aiVector3D cross = normal ^ tangent;
      sign = cross * mesh->mBitangents[index] < 0.0F ? -1.0F : 1.0F;
    }
    glm::vec3 color{0.78F, 0.80F, 0.86F};
    if (mesh->HasVertexColors(0)) {
      const aiColor4D& sourceColor = mesh->mColors[0][index];
      color = {sourceColor.r, sourceColor.g, sourceColor.b};
    }
    const glm::vec3 normalValue{normal.x, normal.y, normal.z};
    const float normalLength = glm::length(normalValue);
    geometry->vertices.push_back({
      {position.x, position.y, position.z}, color,
      normalLength > 1.0e-6F ? normalValue / normalLength : glm::vec3(0,1,0),
      {uv.x, uv.y}, {tangent.x, tangent.y, tangent.z, sign}
    });
  }
  for (unsigned int faceIndex = 0; faceIndex < mesh->mNumFaces; ++faceIndex) {
    const aiFace& face = mesh->mFaces[faceIndex];
    if (face.mNumIndices != 3) continue;
    for (unsigned int corner = 0; corner < 3; ++corner) {
      const unsigned int vertexIndex = face.mIndices[corner];
      if (vertexIndex >= mesh->mNumVertices) {
        throw std::runtime_error("Imported model contains an invalid triangle index.");
      }
      geometry->indices.push_back(vertexIndex);
    }
  }
  if (geometry->indices.empty()) throw std::runtime_error("Imported mesh contains no triangles.");
  geometry->boundsMin = glm::vec3(std::numeric_limits<float>::max());
  geometry->boundsMax = glm::vec3(std::numeric_limits<float>::lowest());
  for (const auto& vertex : geometry->vertices) {
    geometry->boundsMin = glm::min(geometry->boundsMin, vertex.position);
    geometry->boundsMax = glm::max(geometry->boundsMax, vertex.position);
  }
  return geometry;
}

std::string portableAssetPath(const std::filesystem::path& path) {
  std::error_code error;
  const auto relative = std::filesystem::relative(path, std::filesystem::current_path(), error);
  return error ? path.lexically_normal().generic_string() : relative.generic_string();
}

} // namespace

namespace {

glm::mat4 makeTransformMatrix(const TransformComponent& transform) {
  glm::mat4 matrix{1.0F};
  matrix = glm::translate(matrix, transform.position);
  matrix = glm::rotate(matrix, glm::radians(transform.rotation.x), {1.0F, 0.0F, 0.0F});
  matrix = glm::rotate(matrix, glm::radians(transform.rotation.y), {0.0F, 1.0F, 0.0F});
  matrix = glm::rotate(matrix, glm::radians(transform.rotation.z), {0.0F, 0.0F, 1.0F});
  return glm::scale(matrix, transform.scale);
}

bool decomposeTransform(const glm::mat4& matrix, TransformComponent& transform) {
  glm::vec3 skew{0.0F};
  glm::vec4 perspective{0.0F};
  glm::quat orientation{1.0F, 0.0F, 0.0F, 0.0F};
  if (!glm::decompose(matrix, transform.scale, orientation,
                      transform.position, skew, perspective)) {
    return false;
  }
  // TransformComponent stores TRS only. Reject matrices that would require shear
  // instead of silently changing the child's world shape when reparented.
  if (std::abs(skew.x) > 0.001F || std::abs(skew.y) > 0.001F ||
      std::abs(skew.z) > 0.001F) {
    return false;
  }
  transform.rotation = glm::degrees(glm::eulerAngles(orientation));
  return true;
}

} // namespace

Entity& Scene::createEntity(std::string name, EntityKind kind) {
  Entity entity;
  entity.id = nextId_++;
  entity.name = name.empty() ? "Entity" : std::move(name);
  entity.kind = kind;
  if (kind == EntityKind::Mesh) {
    entity.meshRenderer.emplace();
    entity.material.emplace();
  }
  if (kind == EntityKind::Camera) entity.camera.emplace();
  if (kind == EntityKind::DirectionalLight) entity.directionalLight.emplace();
  entities_.push_back(std::move(entity));
  return entities_.back();
}

bool Scene::destroyEntity(std::uint64_t id) {
  Entity* removing = findEntity(id);
  if (!removing) return false;

  const std::uint64_t newParent = removing->parentId;
  const auto children = childrenOf(id);
  std::vector<std::pair<std::uint64_t, TransformComponent>> promotions;
  promotions.reserve(children.size());

  // Compute every promoted child's new local TRS before mutating the hierarchy.
  // If a parent's non-uniform scale would require shear, leave the scene unchanged.
  const glm::mat4 newParentWorld =
    newParent != 0 ? worldMatrix(newParent) : glm::mat4(1.0F);
  for (const auto childId : children) {
    const glm::mat4 childWorld = worldMatrix(childId);
    TransformComponent preserved;
    if (!decomposeTransform(glm::inverse(newParentWorld) * childWorld, preserved)) {
      return false;
    }
    promotions.emplace_back(childId, preserved);
  }
  for (const auto& [childId, transform] : promotions) {
    Entity* child = findEntity(childId);
    if (!child) return false;
    child->transform = transform;
    child->parentId = newParent;
  }

  const auto it = std::find_if(entities_.begin(), entities_.end(),
                               [id](const Entity& entity) { return entity.id == id; });
  if (it == entities_.end()) return false;
  entities_.erase(it);
  return true;
}

Entity* Scene::findEntity(std::uint64_t id) {
  const auto it = std::find_if(entities_.begin(), entities_.end(),
                               [id](const Entity& entity) { return entity.id == id; });
  return it == entities_.end() ? nullptr : &*it;
}

const Entity* Scene::findEntity(std::uint64_t id) const {
  const auto it = std::find_if(entities_.begin(), entities_.end(),
                               [id](const Entity& entity) { return entity.id == id; });
  return it == entities_.end() ? nullptr : &*it;
}

glm::mat4 Scene::localMatrix(std::uint64_t id) const {
  const Entity* entity = findEntity(id);
  return entity ? makeTransformMatrix(entity->transform) : glm::mat4(1.0F);
}

glm::mat4 Scene::worldMatrixRecursive(std::uint64_t id,
                                      std::vector<std::uint64_t>& visiting,
                                      unsigned int depth) const {
  if (id == 0 || depth > 128 ||
      std::find(visiting.begin(), visiting.end(), id) != visiting.end()) {
    return glm::mat4(1.0F);
  }
  const Entity* entity = findEntity(id);
  if (!entity) return glm::mat4(1.0F);

  visiting.push_back(id);
  const glm::mat4 local = makeTransformMatrix(entity->transform);
  const glm::mat4 world = entity->parentId == 0
    ? local : worldMatrixRecursive(entity->parentId, visiting, depth + 1U) * local;
  visiting.pop_back();
  return world;
}

glm::mat4 Scene::worldMatrix(std::uint64_t id) const {
  std::vector<std::uint64_t> visiting;
  visiting.reserve(16);
  return worldMatrixRecursive(id, visiting, 0);
}

glm::vec3 Scene::worldPosition(std::uint64_t id) const {
  return glm::vec3(worldMatrix(id)[3]);
}

std::vector<std::uint64_t> Scene::childrenOf(std::uint64_t parentId) const {
  std::vector<std::uint64_t> result;
  for (const auto& entity : entities_) {
    if (entity.parentId == parentId) result.push_back(entity.id);
  }
  return result;
}

bool Scene::setParent(std::uint64_t childId, std::uint64_t parentId,
                      bool keepWorldTransform) {
  Entity* child = findEntity(childId);
  if (!child || childId == parentId) return false;
  if (parentId != 0 && !findEntity(parentId)) return false;

  std::uint64_t cursor = parentId;
  unsigned int depth = 0;
  while (cursor != 0 && depth++ < 128) {
    if (cursor == childId) return false;
    const Entity* ancestor = findEntity(cursor);
    if (!ancestor) return false;
    cursor = ancestor->parentId;
  }
  if (cursor != 0 || child->parentId == parentId) return false;

  const glm::mat4 oldWorld = keepWorldTransform ? worldMatrix(childId) : glm::mat4(1.0F);
  const glm::mat4 parentWorld = parentId != 0 ? worldMatrix(parentId) : glm::mat4(1.0F);
  if (keepWorldTransform) {
    TransformComponent newLocal;
    if (!decomposeTransform(glm::inverse(parentWorld) * oldWorld, newLocal)) return false;
    child->transform = newLocal;
  }
  child->parentId = parentId;
  return true;
}

std::vector<RenderInstance> Scene::renderInstances() const {
  std::vector<RenderInstance> result;
  result.reserve(entities_.size());

  DirectionalLightComponent sceneLight;
  for (const auto& entity : entities_) {
    if (entity.visible && entity.directionalLight) {
      sceneLight = *entity.directionalLight;
      break;
    }
  }

  std::array<PointLightRenderData, kMaxScenePointLights> scenePointLights{};
  std::uint32_t scenePointLightCount = 0U;
  for (const auto& entity : entities_) {
    if (!entity.visible || !entity.pointLight ||
        scenePointLightCount >= kMaxScenePointLights) continue;
    const auto& source = *entity.pointLight;
    const glm::vec3 worldLightPosition = worldPosition(entity.id);
    if (!std::isfinite(worldLightPosition.x) || !std::isfinite(worldLightPosition.y) ||
        !std::isfinite(worldLightPosition.z)) continue;
    auto& target = scenePointLights[scenePointLightCount++];
    target.position = worldLightPosition;
    target.color = {
      std::isfinite(source.color.r) ? std::clamp(source.color.r, 0.0F, 100.0F) : 1.0F,
      std::isfinite(source.color.g) ? std::clamp(source.color.g, 0.0F, 100.0F) : 1.0F,
      std::isfinite(source.color.b) ? std::clamp(source.color.b, 0.0F, 100.0F) : 1.0F
    };
    target.intensity = std::isfinite(source.intensity)
      ? std::clamp(source.intensity, 0.0F, 100000.0F) : 0.0F;
    target.range = std::isfinite(source.range)
      ? std::clamp(source.range, 0.05F, 5000.0F) : 12.0F;
    target.castShadows = source.castShadows;
    target.shadowBias = std::isfinite(source.shadowBias)
      ? std::clamp(source.shadowBias, 0.0F, 0.5F) : 0.02F;
    target.shadowRadiusTexels = std::isfinite(source.shadowRadiusTexels)
      ? std::clamp(source.shadowRadiusTexels, 0.0F, 8.0F) : 1.5F;
    target.shadowSamples = std::clamp(source.shadowSamples, 4U, 32U);
  }

  std::array<SpotLightRenderData, kMaxSceneSpotLights> sceneSpotLights{};
  std::uint32_t sceneSpotLightCount = 0U;
  for (const auto& entity : entities_) {
    if (!entity.visible || !entity.spotLight ||
        sceneSpotLightCount >= kMaxSceneSpotLights) continue;
    const glm::mat4 lightWorld = worldMatrix(entity.id);
    const glm::vec3 worldLightPosition = glm::vec3(lightWorld[3]);
    glm::vec3 worldDirection = glm::mat3(lightWorld) * glm::vec3(0.0F, 0.0F, -1.0F);
    const float directionLengthSquared = glm::dot(worldDirection, worldDirection);
    if (!std::isfinite(worldLightPosition.x) || !std::isfinite(worldLightPosition.y) ||
        !std::isfinite(worldLightPosition.z) || !std::isfinite(directionLengthSquared) ||
        directionLengthSquared < 1.0e-12F) continue;
    worldDirection *= glm::inversesqrt(directionLengthSquared);

    const auto& source = *entity.spotLight;
    auto& target = sceneSpotLights[sceneSpotLightCount++];
    target.position = worldLightPosition;
    target.direction = worldDirection;
    target.color = {
      std::isfinite(source.color.r) ? std::clamp(source.color.r, 0.0F, 100.0F) : 1.0F,
      std::isfinite(source.color.g) ? std::clamp(source.color.g, 0.0F, 100.0F) : 1.0F,
      std::isfinite(source.color.b) ? std::clamp(source.color.b, 0.0F, 100.0F) : 1.0F
    };
    target.intensity = std::isfinite(source.intensity)
      ? std::clamp(source.intensity, 0.0F, 100000.0F) : 0.0F;
    target.range = std::isfinite(source.range)
      ? std::clamp(source.range, 0.05F, 5000.0F) : 18.0F;
    const float innerDegrees = std::isfinite(source.innerConeDegrees)
      ? std::clamp(source.innerConeDegrees, 0.5F, 89.0F) : 15.0F;
    const float outerDegrees = std::isfinite(source.outerConeDegrees)
      ? std::clamp(source.outerConeDegrees, innerDegrees + 0.5F, 89.5F)
      : std::clamp(30.0F, innerDegrees + 0.5F, 89.5F);
    target.innerConeCos = std::cos(glm::radians(innerDegrees));
    target.outerConeCos = std::cos(glm::radians(outerDegrees));
  }

  for (const auto& entity : entities_) {
    if (!entity.visible || !entity.meshRenderer) continue;

    RenderInstance instance;
    instance.model = worldMatrix(entity.id);
    instance.entityId = entity.id;
    instance.mesh = entity.meshRenderer->geometry;
    instance.material = entity.material.value_or(MaterialComponent{});
    instance.material.baseColor.r *= entity.meshRenderer->tint.r;
    instance.material.baseColor.g *= entity.meshRenderer->tint.g;
    instance.material.baseColor.b *= entity.meshRenderer->tint.b;
    instance.directionalLight = sceneLight;
    instance.pointLights = scenePointLights;
    instance.pointLightCount = scenePointLightCount;
    instance.spotLights = sceneSpotLights;
    instance.spotLightCount = sceneSpotLightCount;
    instance.castShadows = entity.meshRenderer->castShadows;
    instance.receiveShadows = entity.meshRenderer->receiveShadows;
    result.push_back(std::move(instance));
  }
  return result;
}

SceneSnapshot Scene::snapshot() const {
  return {entities_, nextId_, skySettings_};
}

void Scene::restore(const SceneSnapshot& snapshotValue) {
  entities_ = snapshotValue.entities;
  nextId_ = snapshotValue.nextId;
  if (nextId_ == 0) nextId_ = 1;
  skySettings_ = render::sanitizeSkySettings(snapshotValue.skySettings);
}

bool Scene::importModel(const std::filesystem::path& path, std::string* error) {
  const std::string extension = [&]() {
    std::string value = path.extension().string();
    std::transform(value.begin(), value.end(), value.begin(),
      [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
  }();
  if (extension == ".wrl" || extension == ".vrml" || extension == ".x3dv")
    return importVrml97IntoScene(*this, path, error);
  const SceneSnapshot before = snapshot();
  try {
    if (!std::filesystem::is_regular_file(path)) {
      throw std::runtime_error("Model file does not exist: " + path.string());
    }

    Assimp::Importer importer;
    importer.SetPropertyInteger(AI_CONFIG_PP_SBP_REMOVE,
      aiPrimitiveType_POINT | aiPrimitiveType_LINE);
    constexpr unsigned int flags =
      aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_CalcTangentSpace |
      aiProcess_JoinIdenticalVertices | aiProcess_ImproveCacheLocality |
      aiProcess_ValidateDataStructure | aiProcess_FindInvalidData |
      aiProcess_SortByPType | aiProcess_LimitBoneWeights | aiProcess_FlipUVs;
    const aiScene* imported = importer.ReadFile(path.string(), flags);
    if (!imported || !imported->mRootNode || (imported->mFlags & AI_SCENE_FLAGS_INCOMPLETE)) {
      throw std::runtime_error("Assimp could not import this model: " +
                               std::string(importer.GetErrorString()));
    }

    const std::filesystem::path absoluteSource = std::filesystem::absolute(path);
    const auto materialTexturePath = [&](const aiMaterial* material,
                                         const aiScene* sourceScene,
                                         aiTextureType requestedType,
                                         aiTextureType fallbackType) -> std::string {
      aiString textureName;
      aiTextureType selectedType = requestedType;
      if (!material || material->GetTexture(selectedType, 0, &textureName) != AI_SUCCESS) {
        selectedType = fallbackType;
        if (!material || material->GetTexture(selectedType, 0, &textureName) != AI_SUCCESS) return {};
      }
      const std::string authored = textureName.C_Str();
      if (authored.empty()) return {};
      if (authored[0] != '*') {
        const std::filesystem::path referenced = std::filesystem::u8path(authored);
        const auto resolved = referenced.is_absolute() ? referenced : absoluteSource.parent_path() / referenced;
        return std::filesystem::absolute(resolved).lexically_normal().string();
      }

      std::size_t embeddedIndex = 0;
      try { embeddedIndex = static_cast<std::size_t>(std::stoul(authored.substr(1))); }
      catch (...) { return {}; }
      if (embeddedIndex >= sourceScene->mNumTextures) return {};
      const aiTexture* embedded = sourceScene->mTextures[embeddedIndex];
      if (!embedded || embedded->mWidth == 0) return {};

      const auto embeddedFolder = absoluteSource.parent_path() /
        (absoluteSource.stem().string() + "_rage_embedded");
      std::filesystem::create_directories(embeddedFolder);
      std::string hint = embedded->achFormatHint;
      std::transform(hint.begin(), hint.end(), hint.begin(),
        [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
      std::filesystem::path extracted = embeddedFolder /
        ("texture_" + std::to_string(embeddedIndex) + "." + (hint.empty() ? "bmp" : hint));
      if (std::filesystem::exists(extracted)) return extracted.string();

      if (embedded->mHeight == 0) {
        std::ofstream output(extracted, std::ios::binary);
        if (!output) return {};
        output.write(reinterpret_cast<const char*>(embedded->pcData),
                     static_cast<std::streamsize>(embedded->mWidth));
        if (!output) return {};
      } else {
        // WIC can decode a simple uncompressed 32-bit BMP generated from aiTexel.
        const std::uint32_t width = embedded->mWidth;
        const std::uint32_t height = embedded->mHeight;
        const std::uint64_t pixelBytes = static_cast<std::uint64_t>(width) * height * 4ULL;
        if (width == 0 || height == 0 || pixelBytes > 512ULL * 1024ULL * 1024ULL) return {};
        extracted.replace_extension(".bmp");
        std::ofstream output(extracted, std::ios::binary);
        if (!output) return {};
        const auto put16 = [&output](std::uint16_t value) {
          const char bytes[2]{static_cast<char>(value & 0xffU), static_cast<char>((value >> 8U) & 0xffU)};
          output.write(bytes, 2);
        };
        const auto put32 = [&output](std::uint32_t value) {
          const char bytes[4]{static_cast<char>(value & 0xffU), static_cast<char>((value >> 8U) & 0xffU),
            static_cast<char>((value >> 16U) & 0xffU), static_cast<char>((value >> 24U) & 0xffU)};
          output.write(bytes, 4);
        };
        const std::uint32_t fileBytes = static_cast<std::uint32_t>(54ULL + pixelBytes);
        output.put('B'); output.put('M'); put32(fileBytes); put16(0); put16(0); put32(54);
        put32(40); put32(width); put32(height); put16(1); put16(32); put32(0);
        put32(static_cast<std::uint32_t>(pixelBytes)); put32(2835); put32(2835); put32(0); put32(0);
        for (std::uint32_t y = height; y-- > 0;) {
          for (std::uint32_t x = 0; x < width; ++x) {
            const aiTexel& texel = embedded->pcData[static_cast<std::size_t>(y) * width + x];
            const char bgra[4]{static_cast<char>(texel.b), static_cast<char>(texel.g),
                               static_cast<char>(texel.r), static_cast<char>(texel.a)};
            output.write(bgra, 4);
          }
        }
        if (!output) return {};
      }
      return extracted.string();
    };

    std::function<void(const aiNode*, std::uint64_t)> importNode;
    importNode = [&](const aiNode* sourceNode, std::uint64_t parentId) {
      aiVector3D scaling{1.0F, 1.0F, 1.0F};
      aiVector3D position{0.0F, 0.0F, 0.0F};
      aiQuaternion orientation;
      sourceNode->mTransformation.Decompose(scaling, orientation, position);

      const std::string nodeName = sourceNode->mName.length > 0
        ? sourceNode->mName.C_Str() : "Node";
      Entity& group = createEntity(nodeName, EntityKind::Empty);
      const std::uint64_t groupId = group.id;
      group.transform.position = {position.x, position.y, position.z};
      group.transform.rotation = glm::degrees(glm::eulerAngles(
        glm::quat(orientation.w, orientation.x, orientation.y, orientation.z)));
      group.transform.scale = {scaling.x, scaling.y, scaling.z};
      if (parentId != 0 && !setParent(groupId, parentId, false)) {
        throw std::runtime_error("Assimp node hierarchy contains an invalid parent relationship.");
      }

      for (unsigned int index = 0; index < sourceNode->mNumMeshes; ++index) {
        const unsigned int meshIndex = sourceNode->mMeshes[index];
        if (meshIndex >= imported->mNumMeshes) continue;
        const aiMesh* sourceMesh = imported->mMeshes[meshIndex];
        if (!sourceMesh || !sourceMesh->HasPositions() || sourceMesh->mNumVertices == 0) continue;
        if (sourceMesh->mNumVertices > 4'000'000U) {
          throw std::runtime_error("A mesh exceeds the current 4-million-vertex import limit.");
        }

        auto geometry = std::make_shared<MeshGeometry>();
        geometry->vertices.reserve(sourceMesh->mNumVertices);
        const aiVector3D zero{0.0F, 0.0F, 0.0F};
        for (unsigned int vertexIndex = 0; vertexIndex < sourceMesh->mNumVertices; ++vertexIndex) {
          const aiVector3D& p = sourceMesh->mVertices[vertexIndex];
          const aiVector3D& n = sourceMesh->HasNormals() ? sourceMesh->mNormals[vertexIndex] : aiVector3D(0,1,0);
          const aiVector3D& uv = sourceMesh->HasTextureCoords(0) ? sourceMesh->mTextureCoords[0][vertexIndex] : zero;
          const aiVector3D& tangent = sourceMesh->HasTangentsAndBitangents()
            ? sourceMesh->mTangents[vertexIndex] : aiVector3D(1,0,0);
          float handedness = 1.0F;
          if (sourceMesh->HasTangentsAndBitangents()) {
            const aiVector3D bitangent = sourceMesh->mBitangents[vertexIndex];
            const aiVector3D cross = n ^ tangent;
            handedness = cross * bitangent < 0.0F ? -1.0F : 1.0F;
          }
          glm::vec3 color{0.78F, 0.80F, 0.86F};
          if (sourceMesh->HasVertexColors(0)) {
            const aiColor4D& sourceColor = sourceMesh->mColors[0][vertexIndex];
            color = {sourceColor.r, sourceColor.g, sourceColor.b};
          }
          geometry->vertices.push_back({
            {p.x, p.y, p.z}, color, glm::normalize(glm::vec3(n.x,n.y,n.z)),
            {uv.x, uv.y}, {tangent.x,tangent.y,tangent.z,handedness}
          });
        }
        for (unsigned int faceIndex = 0; faceIndex < sourceMesh->mNumFaces; ++faceIndex) {
          const aiFace& face = sourceMesh->mFaces[faceIndex];
          if (face.mNumIndices != 3) continue;
          for (unsigned int corner = 0; corner < 3; ++corner) {
            const unsigned int vertexIndex = face.mIndices[corner];
            if (vertexIndex >= sourceMesh->mNumVertices) {
              throw std::runtime_error("Assimp returned an out-of-range mesh index.");
            }
            geometry->indices.push_back(vertexIndex);
          }
        }
        if (geometry->indices.empty()) continue;
        geometry->boundsMin = glm::vec3(std::numeric_limits<float>::max());
        geometry->boundsMax = glm::vec3(std::numeric_limits<float>::lowest());
        for (const auto& vertex : geometry->vertices) {
          geometry->boundsMin = glm::min(geometry->boundsMin, vertex.position);
          geometry->boundsMax = glm::max(geometry->boundsMax, vertex.position);
        }

        const std::string meshName = sourceMesh->mName.length > 0
          ? sourceMesh->mName.C_Str() : "Mesh_" + std::to_string(meshIndex);
        Entity& meshEntity = createEntity(meshName, EntityKind::Mesh);
        const std::uint64_t meshEntityId = meshEntity.id;
        meshEntity.meshRenderer->assetPath = std::filesystem::absolute(path).lexically_normal().string();
        meshEntity.meshRenderer->assetMeshIndex = meshIndex;
        meshEntity.meshRenderer->geometry = std::move(geometry);
        if (!setParent(meshEntityId, groupId, false)) {
          throw std::runtime_error("Could not attach imported mesh to its source node.");
        }

        if (sourceMesh->mMaterialIndex < imported->mNumMaterials && meshEntity.material) {
          const aiMaterial* sourceMaterial = imported->mMaterials[sourceMesh->mMaterialIndex];
          aiColor4D baseColor(0.78F, 0.80F, 0.86F, 1.0F);
          if (aiGetMaterialColor(sourceMaterial, AI_MATKEY_BASE_COLOR, &baseColor) != AI_SUCCESS) {
            aiGetMaterialColor(sourceMaterial, AI_MATKEY_COLOR_DIFFUSE, &baseColor);
          }
          if (sourceMaterial && sourceMaterial->Get(AI_MATKEY_BASE_COLOR, baseColor) != AI_SUCCESS) {
            sourceMaterial->Get(AI_MATKEY_COLOR_DIFFUSE, baseColor);
          }
          if (baseColor.a >= 0.0F) {
            meshEntity.material->baseColor = {baseColor.r, baseColor.g, baseColor.b, baseColor.a};
          }
          float metallic = meshEntity.material->metallic;
          float roughness = meshEntity.material->roughness;
          if (sourceMaterial) {
            sourceMaterial->Get(AI_MATKEY_METALLIC_FACTOR, metallic);
            sourceMaterial->Get(AI_MATKEY_ROUGHNESS_FACTOR, roughness);
            aiColor3D emissive;
            if (sourceMaterial->Get(AI_MATKEY_COLOR_EMISSIVE, emissive) == AI_SUCCESS) {
              meshEntity.material->emissiveColor = {emissive.r, emissive.g, emissive.b};
            }
            meshEntity.material->baseColorTexture = materialTexturePath(
              sourceMaterial, imported, aiTextureType_BASE_COLOR, aiTextureType_DIFFUSE);
            meshEntity.material->normalTexture = materialTexturePath(
              sourceMaterial, imported, aiTextureType_NORMALS, aiTextureType_HEIGHT);
            meshEntity.material->metallicRoughnessTexture = materialTexturePath(
              sourceMaterial, imported, aiTextureType_UNKNOWN, aiTextureType_SPECULAR);
          }
          meshEntity.material->metallic = std::clamp(metallic, 0.0F, 1.0F);
          meshEntity.material->roughness = std::clamp(roughness, 0.02F, 1.0F);
        }
      }

      for (unsigned int child = 0; child < sourceNode->mNumChildren; ++child) {
        importNode(sourceNode->mChildren[child], groupId);
      }
    };

    Entity& modelRoot = createEntity(path.stem().string(), EntityKind::Empty);
    const std::uint64_t rootId = modelRoot.id;
    importNode(imported->mRootNode, rootId);
    if (entities_.size() == before.entities.size() + 2U) {
      throw std::runtime_error("The selected file contains no renderable triangle meshes.");
    }
    return true;
  } catch (const std::exception& exception) {
    restore(before);
    if (error) *error = exception.what();
    return false;
  }
}

bool Scene::importObj(const std::filesystem::path& path, std::string* error) {
  return importModel(path, error);
}

bool Scene::save(const std::filesystem::path& path, std::string* error) const {
  try {
    Json root;
    root["format"] = "RAGE Scene";
    root["version"] = 13;
    root["skyAtmosphere"] = {
      {"useTimePalette", skySettings_.useTimePalette},
      {"useLocalTime", skySettings_.useLocalTime},
      {"zenithColorSrgb", toJson(skySettings_.zenithColorSrgb)},
      {"horizonColorSrgb", toJson(skySettings_.horizonColorSrgb)},
      {"timeOfDayHours", skySettings_.timeOfDayHours},
      {"latitudeDegrees", skySettings_.latitudeDegrees},
      {"longitudeDegrees", skySettings_.longitudeDegrees},
      {"altitudeMeters", skySettings_.altitudeMeters},
      {"relativeHumidity", skySettings_.relativeHumidity},
      {"aerosolPollution", skySettings_.aerosolPollution}
    };
    root["entities"] = Json::array();

    for (const auto& entity : entities_) {
      Json components = Json::object();
      if (entity.meshRenderer) {
        components["meshRenderer"] = {
          {"assetPath", storeSceneRelativePath(entity.meshRenderer->assetPath, path)},
          {"assetMeshIndex", entity.meshRenderer->assetMeshIndex},
          {"tint", toJson(entity.meshRenderer->tint)},
          {"castShadows", entity.meshRenderer->castShadows},
          {"receiveShadows", entity.meshRenderer->receiveShadows}
        };
      }
      if (entity.material) {
        components["material"] = {
          {"shadingModel", static_cast<int>(entity.material->shadingModel)},
          {"baseColor", toJson(entity.material->baseColor)},
          {"metallic", entity.material->metallic},
          {"roughness", entity.material->roughness},
          {"ambientOcclusion", entity.material->ambientOcclusion},
          {"emissiveColor", toJson(entity.material->emissiveColor)},
          {"emissiveStrength", entity.material->emissiveStrength},
          {"clearcoat", entity.material->clearcoat},
          {"clearcoatRoughness", entity.material->clearcoatRoughness},
          {"wetness", entity.material->wetness},
          {"dustAmount", entity.material->dustAmount},
          {"baseColorTexture", storeSceneRelativePath(entity.material->baseColorTexture, path)},
          {"normalTexture", storeSceneRelativePath(entity.material->normalTexture, path)},
          {"metallicRoughnessTexture", storeSceneRelativePath(entity.material->metallicRoughnessTexture, path)},
          {"occlusionTexture", storeSceneRelativePath(entity.material->occlusionTexture, path)},
          {"emissiveTexture", storeSceneRelativePath(entity.material->emissiveTexture, path)}
        };
      }
      if (entity.camera) {
        components["camera"] = {
          {"fieldOfView", entity.camera->fieldOfView},
          {"nearClip", entity.camera->nearClip},
          {"farClip", entity.camera->farClip},
          {"primary", entity.camera->primary}
        };
      }
      if (entity.directionalLight) {
        components["directionalLight"] = {
          {"direction", toJson(entity.directionalLight->direction)},
          {"color", toJson(entity.directionalLight->color)},
          {"intensity", entity.directionalLight->intensity},
          {"castShadows", entity.directionalLight->castShadows}
        };
      }
      if (entity.pointLight) {
        components["pointLight"] = {
          {"color", toJson(entity.pointLight->color)},
          {"intensity", entity.pointLight->intensity},
          {"range", entity.pointLight->range},
          {"castShadows", entity.pointLight->castShadows},
          {"shadowBias", entity.pointLight->shadowBias},
          {"shadowRadiusTexels", entity.pointLight->shadowRadiusTexels},
          {"shadowSamples", entity.pointLight->shadowSamples}
        };
      }
      if (entity.spotLight) {
        components["spotLight"] = {
          {"color", toJson(entity.spotLight->color)},
          {"intensity", entity.spotLight->intensity},
          {"range", entity.spotLight->range},
          {"innerConeDegrees", entity.spotLight->innerConeDegrees},
          {"outerConeDegrees", entity.spotLight->outerConeDegrees}
        };
      }
      if (entity.script) {
        components["script"] = {
          {"assetPath", storeSceneRelativePath(entity.script->assetPath, path)},
          {"enabled", entity.script->enabled}
        };
      }
      if (entity.rigidBody) {
        components["rigidBody"] = {
          {"mass", entity.rigidBody->mass},
          {"radius", entity.rigidBody->radius},
          {"restitution", entity.rigidBody->restitution},
          {"velocity", toJson(entity.rigidBody->velocity)},
          {"dynamic", entity.rigidBody->dynamic}
        };
      }

      root["entities"].push_back({
        {"id", entity.id},
        {"name", entity.name},
        {"kind", static_cast<int>(entity.kind)},
        {"parentId", entity.parentId},
        {"visible", entity.visible},
        {"components", std::move(components)},
        {"transform", {
          {"position", toJson(entity.transform.position)},
          {"rotation", toJson(entity.transform.rotation)},
          {"scale", toJson(entity.transform.scale)}
        }}
      });
    }

    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    const auto temporaryPath = path.string() + ".tmp";
    {
      std::ofstream output(temporaryPath, std::ios::binary | std::ios::trunc);
      if (!output) throw std::runtime_error("Could not open scene for writing.");
      output << root.dump(2);
      if (!output.good()) throw std::runtime_error("Scene write failed.");
    }

    std::error_code errorCode;
    std::filesystem::remove(path, errorCode);
    errorCode.clear();
    std::filesystem::rename(temporaryPath, path, errorCode);
    if (errorCode) throw std::runtime_error("Could not finalize scene: " + errorCode.message());
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

bool Scene::load(const std::filesystem::path& path, std::string* error) {
  try {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Scene file not found.");

    Json root;
    input >> root;
    const int version = root.value("version", 0);
    if (!root.is_object() || root.value("format", std::string{}) != "RAGE Scene" ||
        (version < 1 || version > 13) || !root.contains("entities") ||
        !root["entities"].is_array()) {
      throw std::runtime_error("Unsupported or invalid RAGE scene.");
    }

    render::SkySettings loadedSkySettings;
    if (root.contains("skyAtmosphere") && root["skyAtmosphere"].is_object()) {
      const auto& sky = root["skyAtmosphere"];
      loadedSkySettings.useTimePalette = sky.value("useTimePalette", loadedSkySettings.useTimePalette);
      loadedSkySettings.useLocalTime = sky.value("useLocalTime", loadedSkySettings.useLocalTime);
      loadedSkySettings.zenithColorSrgb = fromJson(
        sky.value("zenithColorSrgb", Json{}), loadedSkySettings.zenithColorSrgb);
      loadedSkySettings.horizonColorSrgb = fromJson(
        sky.value("horizonColorSrgb", Json{}), loadedSkySettings.horizonColorSrgb);
      loadedSkySettings.timeOfDayHours = sky.value("timeOfDayHours", loadedSkySettings.timeOfDayHours);
      loadedSkySettings.latitudeDegrees = sky.value("latitudeDegrees", loadedSkySettings.latitudeDegrees);
      loadedSkySettings.longitudeDegrees = sky.value("longitudeDegrees", loadedSkySettings.longitudeDegrees);
      loadedSkySettings.altitudeMeters = sky.value("altitudeMeters", loadedSkySettings.altitudeMeters);
      loadedSkySettings.relativeHumidity = sky.value("relativeHumidity", loadedSkySettings.relativeHumidity);
      loadedSkySettings.aerosolPollution = sky.value("aerosolPollution", loadedSkySettings.aerosolPollution);
    }
    loadedSkySettings = render::sanitizeSkySettings(loadedSkySettings);

    std::vector<Entity> loadedEntities;
    loadedEntities.reserve(root["entities"].size());
    std::unordered_map<std::string, std::shared_ptr<MeshGeometry>> geometryCache;
    std::uint64_t maximumId = 0;

    for (const auto& item : root["entities"]) {
      Entity entity;
      entity.id = item.at("id").get<std::uint64_t>();
      if (entity.id == 0) throw std::runtime_error("Entity ID cannot be zero.");

      entity.name = item.value("name", std::string("Entity"));
      entity.kind = parseKind(item.at("kind"));
      entity.visible = item.value("visible", true);
      entity.parentId = version >= 3 ? item.value("parentId", std::uint64_t{0}) : 0;

      const auto& transform = item.at("transform");
      entity.transform.position = fromJson(transform.value("position", Json{}), glm::vec3(0.0F));
      entity.transform.rotation = fromJson(transform.value("rotation", Json{}), glm::vec3(0.0F));
      entity.transform.scale = fromJson(transform.value("scale", Json{}), glm::vec3(1.0F));

      if (version < 3) {
        if (entity.kind == EntityKind::Mesh) {
          entity.meshRenderer.emplace();
          entity.material.emplace();
        }
        if (entity.kind == EntityKind::Camera) entity.camera.emplace();
        if (entity.kind == EntityKind::DirectionalLight) entity.directionalLight.emplace();

        const std::string assetPath = item.value("assetPath", std::string{});
        if (!assetPath.empty()) {
          if (!entity.meshRenderer) entity.meshRenderer.emplace();
          entity.meshRenderer->assetPath = assetPath;
        }
      } else {
        const Json components = item.value("components", Json::object());
        if (components.contains("meshRenderer")) {
          const auto& component = components["meshRenderer"];
          entity.meshRenderer.emplace();
          entity.meshRenderer->assetPath = component.value("assetPath", std::string{});
          entity.meshRenderer->assetMeshIndex = component.value("assetMeshIndex", 0U);
          entity.meshRenderer->tint = fromJson(component.value("tint", Json{}), glm::vec3(1.0F));
          entity.meshRenderer->castShadows = component.value("castShadows", true);
          entity.meshRenderer->receiveShadows = component.value("receiveShadows", true);
        }
        if (components.contains("material")) {
          const auto& component = components["material"];
          entity.material.emplace();
          const int shadingModel = component.value("shadingModel", 0);
          if (shadingModel < 0 || shadingModel > 2) {
            throw std::runtime_error("Scene contains an unsupported material shading model.");
          }
          entity.material->shadingModel = static_cast<ShadingModel>(shadingModel);
          entity.material->baseColor = fromJson(
            component.value("baseColor", Json{}), glm::vec4(0.78F, 0.80F, 0.86F, 1.0F));
          entity.material->metallic = component.value("metallic", 0.0F);
          entity.material->roughness = component.value("roughness", 0.75F);
          entity.material->ambientOcclusion = component.value("ambientOcclusion", 1.0F);
          entity.material->emissiveColor = fromJson(
            component.value("emissiveColor", Json{}), glm::vec3(0.0F));
          entity.material->emissiveStrength = component.value("emissiveStrength", 0.0F);
          entity.material->clearcoat = std::clamp(component.value("clearcoat", 0.0F), 0.0F, 1.0F);
          entity.material->clearcoatRoughness =
            std::clamp(component.value("clearcoatRoughness", 0.1F), 0.04F, 1.0F);
          entity.material->wetness = std::clamp(component.value("wetness", 0.0F), 0.0F, 1.0F);
          entity.material->dustAmount = std::clamp(component.value("dustAmount", 0.0F), 0.0F, 1.0F);
          entity.material->baseColorTexture = component.value("baseColorTexture", std::string{});
          entity.material->normalTexture = component.value("normalTexture", std::string{});
          entity.material->metallicRoughnessTexture =
            component.value("metallicRoughnessTexture", std::string{});
          entity.material->occlusionTexture = component.value("occlusionTexture", std::string{});
          entity.material->emissiveTexture = component.value("emissiveTexture", std::string{});
        }
        if (components.contains("camera")) {
          const auto& component = components["camera"];
          entity.camera.emplace();
          entity.camera->fieldOfView = component.value("fieldOfView", 60.0F);
          entity.camera->nearClip = component.value("nearClip", 0.1F);
          entity.camera->farClip = component.value("farClip", 1000.0F);
          entity.camera->primary = component.value("primary", false);
        }
        if (components.contains("directionalLight")) {
          const auto& component = components["directionalLight"];
          entity.directionalLight.emplace();
          entity.directionalLight->direction = fromJson(
            component.value("direction", Json{}), glm::vec3(-0.4F, -1.0F, -0.3F));
          entity.directionalLight->color = fromJson(
            component.value("color", Json{}), glm::vec3(1.0F));
          entity.directionalLight->intensity = component.value("intensity", 1.0F);
          entity.directionalLight->castShadows = component.value("castShadows", true);
        }
        if (components.contains("pointLight")) {
          const auto& component = components["pointLight"];
          entity.pointLight.emplace();
          entity.pointLight->color = fromJson(component.value("color", Json{}), glm::vec3(1.0F));
          const float intensity = component.value("intensity", 45.0F);
          const float range = component.value("range", 12.0F);
          const float shadowBias = component.value("shadowBias", 0.02F);
          const float shadowRadius = component.value("shadowRadiusTexels", 1.5F);
          entity.pointLight->intensity = std::isfinite(intensity)
            ? std::clamp(intensity, 0.0F, 100000.0F) : 45.0F;
          entity.pointLight->range = std::isfinite(range)
            ? std::clamp(range, 0.05F, 5000.0F) : 12.0F;
          entity.pointLight->castShadows = component.value("castShadows", true);
          entity.pointLight->shadowBias = std::isfinite(shadowBias)
            ? std::clamp(shadowBias, 0.0F, 0.5F) : 0.02F;
          entity.pointLight->shadowRadiusTexels = std::isfinite(shadowRadius)
            ? std::clamp(shadowRadius, 0.0F, 8.0F) : 1.5F;
          entity.pointLight->shadowSamples = std::clamp(component.value("shadowSamples", 16U), 4U, 32U);
        }
        if (components.contains("spotLight")) {
          const auto& component = components["spotLight"];
          entity.spotLight.emplace();
          entity.spotLight->color = fromJson(
            component.value("color", Json{}), glm::vec3(1.0F));
          const float intensity = component.value("intensity", 50.0F);
          const float range = component.value("range", 18.0F);
          const float innerDegrees = component.value("innerConeDegrees", 15.0F);
          const float outerDegrees = component.value("outerConeDegrees", 30.0F);
          entity.spotLight->intensity = std::isfinite(intensity)
            ? std::clamp(intensity, 0.0F, 100000.0F) : 50.0F;
          entity.spotLight->range = std::isfinite(range)
            ? std::clamp(range, 0.05F, 5000.0F) : 18.0F;
          entity.spotLight->innerConeDegrees = std::isfinite(innerDegrees)
            ? std::clamp(innerDegrees, 0.5F, 89.0F) : 15.0F;
          entity.spotLight->outerConeDegrees = std::isfinite(outerDegrees)
            ? std::clamp(outerDegrees, entity.spotLight->innerConeDegrees + 0.5F, 89.5F)
            : std::clamp(30.0F, entity.spotLight->innerConeDegrees + 0.5F, 89.5F);
        }
        if (components.contains("script")) {
          const auto& component = components["script"];
          entity.script.emplace();
          entity.script->assetPath = component.value("assetPath", std::string{});
          entity.script->enabled = component.value("enabled", true);
        }
        if (components.contains("rigidBody")) {
          const auto& component = components["rigidBody"];
          entity.rigidBody.emplace();
          entity.rigidBody->mass = std::max(component.value("mass", 1.0F), 0.001F);
          entity.rigidBody->radius = std::max(component.value("radius", 0.5F), 0.001F);
          entity.rigidBody->restitution = std::clamp(component.value("restitution", 0.05F), 0.0F, 1.0F);
          entity.rigidBody->velocity = fromJson(component.value("velocity", Json{}), glm::vec3(0.0F));
          entity.rigidBody->dynamic = component.value("dynamic", true);
        }
      }

      const auto resolveStoredAssetPath = [&](std::string& storedPath) {
        if (!storedPath.empty()) storedPath = resolveSceneRelativePath(storedPath, path, version);
      };
      if (entity.meshRenderer) resolveStoredAssetPath(entity.meshRenderer->assetPath);
      if (entity.script) resolveStoredAssetPath(entity.script->assetPath);
      if (entity.material) {
        resolveStoredAssetPath(entity.material->baseColorTexture);
        resolveStoredAssetPath(entity.material->normalTexture);
        resolveStoredAssetPath(entity.material->metallicRoughnessTexture);
        resolveStoredAssetPath(entity.material->occlusionTexture);
        resolveStoredAssetPath(entity.material->emissiveTexture);
      }

      if (entity.meshRenderer && !entity.meshRenderer->assetPath.empty()) {
        const std::string& sourceAsset = entity.meshRenderer->assetPath;
        if (sourceAsset.rfind("builtin://", 0) == 0) {
          const std::string primitive = sourceAsset.substr(std::string("builtin://").size());
          std::optional<PrimitiveType> primitiveType;
          if (primitive == "Cube") primitiveType = PrimitiveType::Cube;
          else if (primitive == "Plane") primitiveType = PrimitiveType::Plane;
          else if (primitive == "UV Sphere") primitiveType = PrimitiveType::UvSphere;
          else if (primitive == "Cylinder") primitiveType = PrimitiveType::Cylinder;
          else if (primitive == "Cone") primitiveType = PrimitiveType::Cone;
          else if (primitive == "Torus") primitiveType = PrimitiveType::Torus;
          if (!primitiveType) throw std::runtime_error("Unknown RAGE built-in mesh: " + primitive);
          entity.meshRenderer->geometry = createPrimitiveGeometry(*primitiveType);
        } else {
          const std::filesystem::path assetPath = std::filesystem::u8path(sourceAsset);
          const std::string cacheKey = std::filesystem::absolute(assetPath).lexically_normal().string() +
            "#" + std::to_string(entity.meshRenderer->assetMeshIndex);
          const auto cached = geometryCache.find(cacheKey);
          if (cached != geometryCache.end()) {
            entity.meshRenderer->geometry = cached->second;
          } else {
            std::string extension = assetPath.extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
              [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            auto geometry = (extension == ".wrl" || extension == ".vrml" || extension == ".x3dv")
              ? loadVrml97MeshGeometry(assetPath, entity.meshRenderer->assetMeshIndex)
              : loadAssimpMeshGeometry(assetPath, entity.meshRenderer->assetMeshIndex);
            geometryCache.emplace(cacheKey, geometry);
            entity.meshRenderer->geometry = std::move(geometry);
          }
        }
      }

      maximumId = std::max(maximumId, entity.id);
      loadedEntities.push_back(std::move(entity));
    }

    std::sort(loadedEntities.begin(), loadedEntities.end(),
              [](const Entity& a, const Entity& b) { return a.id < b.id; });

    // Validate all parent references and reject cycles before replacing the live scene.
    for (const auto& entity : loadedEntities) {
      if (entity.parentId == 0) continue;
      const auto parentIt = std::find_if(loadedEntities.begin(), loadedEntities.end(),
        [&entity](const Entity& candidate) { return candidate.id == entity.parentId; });
      if (parentIt == loadedEntities.end() || entity.parentId == entity.id) {
        throw std::runtime_error("Scene contains an invalid parent reference.");
      }
      std::uint64_t cursor = entity.parentId;
      unsigned int depth = 0;
      while (cursor != 0 && depth++ <= loadedEntities.size()) {
        if (cursor == entity.id) throw std::runtime_error("Scene hierarchy contains a cycle.");
        const auto current = std::find_if(loadedEntities.begin(), loadedEntities.end(),
          [cursor](const Entity& candidate) { return candidate.id == cursor; });
        if (current == loadedEntities.end()) break;
        cursor = current->parentId;
      }
      if (depth > loadedEntities.size() + 1U) {
        throw std::runtime_error("Scene hierarchy exceeds the maximum depth.");
      }
    }

    entities_ = std::move(loadedEntities);
    nextId_ = maximumId + 1;
    if (nextId_ == 0) nextId_ = 1;
    skySettings_ = loadedSkySettings;
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

} // namespace rage
