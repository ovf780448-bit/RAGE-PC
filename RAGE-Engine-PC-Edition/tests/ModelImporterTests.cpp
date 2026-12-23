#include "scene/Scene.hpp"
#include "scene/PrimitiveMeshes.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

template <typename Operation>
void requireWithError(Operation&& operation, std::string& error, const char* label) {
  error.clear();
  if (!operation()) {
    const std::string detail = error.empty() ? "No diagnostic was provided." : error;
    throw std::runtime_error(std::string(label) + ": " + detail);
  }
}

std::string encodeBase64(const std::vector<std::uint8_t>& input) {
  static constexpr char alphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string output;
  output.reserve(((input.size()+2U)/3U)*4U);
  for (std::size_t i=0;i<input.size();i+=3U) {
    const std::uint32_t a=input[i];
    const std::uint32_t b=i+1U<input.size()?input[i+1U]:0U;
    const std::uint32_t c=i+2U<input.size()?input[i+2U]:0U;
    const std::uint32_t value=(a<<16U)|(b<<8U)|c;
    output.push_back(alphabet[(value>>18U)&63U]);
    output.push_back(alphabet[(value>>12U)&63U]);
    output.push_back(i+1U<input.size()?alphabet[(value>>6U)&63U]:'=');
    output.push_back(i+2U<input.size()?alphabet[value&63U]:'=');
  }
  return output;
}

void appendFloat(std::vector<std::uint8_t>& bytes, float value) {
  std::array<std::uint8_t,sizeof(float)> raw{};
  std::memcpy(raw.data(),&value,sizeof(float));
  bytes.insert(bytes.end(),raw.begin(),raw.end());
}

void appendU16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value&0xffU));
  bytes.push_back(static_cast<std::uint8_t>((value>>8U)&0xffU));
}

void appendU32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value&0xffU));
  bytes.push_back(static_cast<std::uint8_t>((value>>8U)&0xffU));
  bytes.push_back(static_cast<std::uint8_t>((value>>16U)&0xffU));
  bytes.push_back(static_cast<std::uint8_t>((value>>24U)&0xffU));
}

std::size_t meshCount(const rage::Scene& scene) {
  std::size_t count=0;
  for(const auto& entity:scene.entities()) if(entity.meshRenderer) ++count;
  return count;
}
}

int main() {
  namespace fs=std::filesystem;
  const auto suffix=std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path root=fs::temp_directory_path()/("RAGE_ModelImportTests_"+std::to_string(suffix));
  try {
    fs::create_directories(root);

    // Built-in engine assets are saved by reference and reconstructed by RAGE.
    rage::Scene builtinScene;
    auto& builtinCube=builtinScene.createEntity("Cube",rage::EntityKind::Mesh);
    builtinCube.meshRenderer->assetPath="builtin://Cube";
    builtinCube.meshRenderer->geometry=rage::createPrimitiveGeometry(rage::PrimitiveType::Cube);
    const fs::path builtinScenePath=root/"builtin.ragescene";
    std::string builtinError;
    requireWithError([&] { return builtinScene.save(builtinScenePath,&builtinError); }, builtinError, "Saving built-in scene failed");
    rage::Scene builtinReloaded;
    requireWithError([&] { return builtinReloaded.load(builtinScenePath,&builtinError); }, builtinError, "Reloading built-in scene failed");
    require(meshCount(builtinReloaded)==1U &&
            builtinReloaded.renderInstances().front().mesh != nullptr,
            "Built-in engine primitives must survive scene save and reopen.");

    const fs::path objPath=root/"triangle.obj";
    {
      std::ofstream obj(objPath);
      obj << "mtllib triangle.mtl\n"
             "v 0 0 0\n"
             "v 1 0 0\n"
             "v 0 1 0\n"
             "vt 0 0\nvt 1 0\nvt 0 1\n"
             "vn 0 0 1\n"
             "usemtl Default\n"
             "f 1/1/1 2/2/1 3/3/1\n";
      std::ofstream mtl(root/"triangle.mtl");
      mtl << "newmtl Default\nKd 0.8 0.6 0.4\n";
    }
    rage::Scene objScene;
    std::string error;
    requireWithError([&] { return objScene.importModel(objPath,&error); }, error, "OBJ import failed");
    require(meshCount(objScene)==1U,"OBJ importer should create one mesh entity.");
    const auto objScenePath=root/"obj.ragescene";
    requireWithError([&] { return objScene.save(objScenePath,&error); }, error, "Saving OBJ scene failed");
    rage::Scene objReloaded;
    requireWithError([&] { return objReloaded.load(objScenePath,&error); }, error, "Reloading OBJ scene failed");
    require(meshCount(objReloaded)==1U,"OBJ geometry must reload from the source asset.");
    require(objReloaded.renderInstances().size()>=1U,"OBJ reload must produce a render instance.");

    std::vector<std::uint8_t> gltfBinary;
    for(float value: {0.0F,0.0F,0.0F, 1.0F,0.0F,0.0F, 0.0F,1.0F,0.0F})
      appendFloat(gltfBinary,value);
    for(std::uint16_t value: {0U,1U,2U}) appendU16(gltfBinary,value);
    const fs::path gltfPath=root/"triangle.gltf";
    {
      std::ofstream gltf(gltfPath);
      gltf << "{\n"
        << "\"asset\":{\"version\":\"2.0\",\"generator\":\"RAGE tests\"},\n"
        << "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        << encodeBase64(gltfBinary) << "\",\"byteLength\":42}],\n"
        << "\"bufferViews\":["
           "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36,\"target\":34962},"
           "{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6,\"target\":34963}],\n"
        << "\"accessors\":["
           "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},"
           "{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}],\n"
        << "\"meshes\":[{\"name\":\"TriangleMesh\",\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"mode\":4}]}],\n"
        << "\"nodes\":[{\"name\":\"TriangleNode\",\"mesh\":0}],\n"
        << "\"scenes\":[{\"nodes\":[0]}],\"scene\":0\n}";
    }
    rage::Scene gltfScene;
    requireWithError([&] { return gltfScene.importModel(gltfPath,&error); }, error, "glTF 2.0 import failed");
    require(meshCount(gltfScene)==1U,"glTF importer should create one mesh entity.");
    const auto gltfScenePath=root/"gltf.ragescene";
    requireWithError([&] { return gltfScene.save(gltfScenePath,&error); }, error, "Saving glTF scene failed");
    rage::Scene gltfReloaded;
    requireWithError([&] { return gltfReloaded.load(gltfScenePath,&error); }, error, "Reloading glTF scene failed");
    require(meshCount(gltfReloaded)==1U,"glTF geometry must reload from the source asset.");

    // A GLB 2.0 file shares the glTF mesh/accessor schema but stores JSON and
    // binary buffer chunks in the same container.
    std::string glbJson =
      "{\"asset\":{\"version\":\"2.0\",\"generator\":\"RAGE GLB tests\"},"
      "\"buffers\":[{\"byteLength\":42}],"
      "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36,\"target\":34962},"
      "{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6,\"target\":34963}],"
      "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},"
      "{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}],"
      "\"meshes\":[{\"name\":\"GLBTriangle\",\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"mode\":4}]}],"
      "\"nodes\":[{\"name\":\"GLBNode\",\"mesh\":0}],"
      "\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";
    while ((glbJson.size() & 3U) != 0U) glbJson.push_back(' ');
    std::vector<std::uint8_t> glbBytes;
    std::vector<std::uint8_t> glbBinary = gltfBinary;
    while ((glbBinary.size() & 3U) != 0U) glbBinary.push_back(0U);
    const std::uint32_t jsonChunkLength = static_cast<std::uint32_t>(glbJson.size());
    const std::uint32_t binaryChunkLength = static_cast<std::uint32_t>(glbBinary.size());
    const std::uint32_t glbTotalLength = 12U + 8U + jsonChunkLength + 8U + binaryChunkLength;
    appendU32(glbBytes,0x46546c67U); // glTF magic
    appendU32(glbBytes,2U);
    appendU32(glbBytes,glbTotalLength);
    appendU32(glbBytes,jsonChunkLength);
    appendU32(glbBytes,0x4e4f534aU); // JSON chunk
    glbBytes.insert(glbBytes.end(),glbJson.begin(),glbJson.end());
    appendU32(glbBytes,binaryChunkLength);
    appendU32(glbBytes,0x004e4942U); // BIN chunk
    glbBytes.insert(glbBytes.end(),glbBinary.begin(),glbBinary.end());
    const fs::path glbPath=root/"triangle.glb";
    {
      std::ofstream output(glbPath,std::ios::binary);
      output.write(reinterpret_cast<const char*>(glbBytes.data()),
                   static_cast<std::streamsize>(glbBytes.size()));
    }
    rage::Scene glbScene;
    requireWithError([&] { return glbScene.importModel(glbPath,&error); }, error, "GLB 2.0 import failed");
    require(meshCount(glbScene)==1U,"GLB 2.0 importer should create one mesh entity.");
    const auto glbScenePath=root/"glb.ragescene";
    requireWithError([&] { return glbScene.save(glbScenePath,&error); }, error, "Saving GLB scene failed");
    rage::Scene glbReloaded;
    requireWithError([&] { return glbReloaded.load(glbScenePath,&error); }, error, "Reloading GLB scene failed");
    require(meshCount(glbReloaded)==1U,"GLB geometry must reload from the source asset.");

    const fs::path vrmlPath=root/"triangle.wrl";
    {
      std::ofstream vrml(vrmlPath);
      vrml << "#VRML V2.0 utf8\n"
              "Shape { geometry IndexedFaceSet { "
              "coord Coordinate { point [ 0 0 0, 1 0 0, 0 1 0 ] } "
              "coordIndex [ 0, 1, 2, -1 ] } }\n";
    }
    rage::Scene vrmlScene;
    requireWithError([&] { return vrmlScene.importModel(vrmlPath,&error); }, error, "VRML97 import failed");
    require(meshCount(vrmlScene)==1U,"VRML97 IndexedFaceSet importer should create one mesh entity.");
    const auto vrmlScenePath=root/"vrml.ragescene";
    requireWithError([&] { return vrmlScene.save(vrmlScenePath,&error); }, error, "Saving VRML scene failed");
    rage::Scene vrmlReloaded;
    requireWithError([&] { return vrmlReloaded.load(vrmlScenePath,&error); }, error, "Reloading VRML scene failed");
    require(meshCount(vrmlReloaded)==1U,"VRML geometry must reload from the source asset.");

    const fs::path x3dvPath=root/"triangle.x3dv";
    {
      std::ofstream x3dv(x3dvPath);
      x3dv << "#X3D V3.3 utf8\n"
              "Shape { geometry IndexedFaceSet { "
              "coord Coordinate { point [ 0 0 0, 1 0 0, 0 1 0 ] } "
              "coordIndex [ 0, 1, 2, -1 ] } }\n";
    }
    rage::Scene x3dvScene;
    requireWithError([&] { return x3dvScene.importModel(x3dvPath,&error); }, error, "X3D Classic import failed");
    require(meshCount(x3dvScene)==1U,"X3D Classic importer should create one mesh entity.");
    const auto x3dvScenePath=root/"x3dv.ragescene";
    requireWithError([&] { return x3dvScene.save(x3dvScenePath,&error); }, error, "Saving X3D scene failed");
    rage::Scene x3dvReloaded;
    requireWithError([&] { return x3dvReloaded.load(x3dvScenePath,&error); }, error, "Reloading X3D scene failed");
    require(meshCount(x3dvReloaded)==1U,"X3D Classic geometry must reload from the source asset.");

    // Version 10 stores imported paths relative to the scene file,
    // so moving the complete project folder keeps model and texture references valid.
    const fs::path portableProject = root / "portable_project";
    const fs::path portableModels = portableProject / "Assets" / "Models";
    const fs::path portableScenes = portableProject / "Scenes";
    const fs::path portableObj = portableModels / "portable.obj";
    const fs::path portableMtl = portableModels / "portable.mtl";
    const fs::path portableTexture = portableModels / "albedo.png";
    fs::create_directories(portableModels);
    fs::create_directories(portableScenes);
    {
      std::ofstream obj(portableObj);
      obj << "mtllib portable.mtl\n"
             "v 0 0 0\n"
             "v 1 0 0\n"
             "v 0 1 0\n"
             "usemtl Painted\n"
             "f 1 2 3\n";
      std::ofstream mtl(portableMtl);
      mtl << "newmtl Painted\n"
             "Kd 0.8 0.5 0.2\n"
             "map_Kd albedo.png\n";
      std::ofstream texture(portableTexture, std::ios::binary);
      texture << "texture";
    }
    rage::Scene portableScene;
    portableScene.skySettings().useTimePalette = false;
    portableScene.skySettings().zenithColorSrgb = rage::render::srgbHexColor(0x00BFFFU);
    portableScene.skySettings().relativeHumidity = 0.67F;
    portableScene.skySettings().aerosolPollution = 0.18F;
    portableScene.skySettings().latitudeDegrees = -3.0F;
    portableScene.skySettings().longitudeDegrees = -60.0F;
    requireWithError([&] { return portableScene.importModel(portableObj,&error); },
                     error, "Portable OBJ import failed");
    const fs::path portableScenePath = portableScenes / "Portable.ragescene";
    requireWithError([&] { return portableScene.save(portableScenePath,&error); },
                     error, "Saving portable scene failed");

    nlohmann::json portableJson;
    {
      std::ifstream input(portableScenePath);
      input >> portableJson;
    }
    require(portableJson.value("version", 0) == 12,
            "New scenes must use serialization version 12.");
    require(portableJson.contains("skyAtmosphere") &&
            !portableJson["skyAtmosphere"].value("useTimePalette", true),
            "Scene version 12 must persist sky atmosphere settings.");
    bool sawPortableModelReference = false;
    bool sawPortableTextureReference = false;
    for (auto& entity : portableJson["entities"]) {
      auto& components = entity["components"];
      if (components.contains("meshRenderer")) {
        const auto stored = components["meshRenderer"].value("assetPath", std::string{});
        if (stored.rfind("@scene/", 0) == 0) sawPortableModelReference = true;
      }
      if (components.contains("material")) {
        const auto stored = components["material"].value("baseColorTexture", std::string{});
        if (stored.rfind("@scene/", 0) == 0) sawPortableTextureReference = true;
      }
    }
    require(sawPortableModelReference,
            "Scene version 12 must store model references relative to the scene.");
    require(sawPortableTextureReference,
            "Scene version 12 must store material texture references relative to the scene.");

    // Older version 8 scenes keep their absolute path interpretation.
    auto legacyJson = portableJson;
    legacyJson["version"] = 8;
    for (auto& entity : legacyJson["entities"]) {
      auto& components = entity["components"];
      if (components.contains("meshRenderer"))
        components["meshRenderer"]["assetPath"] = portableObj.string();
      if (components.contains("material"))
        components["material"]["baseColorTexture"] = portableTexture.string();
    }
    const fs::path legacyScenePath = portableScenes / "LegacyV8.ragescene";
    {
      std::ofstream output(legacyScenePath);
      output << legacyJson.dump(2);
    }
    rage::Scene legacyScene;
    requireWithError([&] { return legacyScene.load(legacyScenePath,&error); },
                     error, "Loading legacy version 8 scene failed");
    require(meshCount(legacyScene) == 1U,
            "Legacy version 8 scene must still reload its model.");

    const fs::path movedProject = root / "relocated_project";
    fs::rename(portableProject, movedProject);
    rage::Scene movedScene;
    const fs::path movedScenePath = movedProject / "Scenes" / "Portable.ragescene";
    requireWithError([&] { return movedScene.load(movedScenePath,&error); },
                     error, "Loading moved version 12 project failed");
    require(meshCount(movedScene) == 1U,
            "Moved version 12 project must reload imported geometry.");
    require(!movedScene.skySettings().useTimePalette &&
            glm::length(movedScene.skySettings().zenithColorSrgb -
              rage::render::srgbHexColor(0x00BFFFU)) < 1.0e-4F &&
            std::abs(movedScene.skySettings().relativeHumidity - 0.67F) < 1.0e-4F &&
            std::abs(movedScene.skySettings().latitudeDegrees + 3.0F) < 1.0e-4F &&
            std::abs(movedScene.skySettings().longitudeDegrees + 60.0F) < 1.0e-4F,
            "Moved scene must preserve zenith color, location and atmospheric conditions.");
    bool foundMovedModel = false;
    bool foundMovedTexture = false;
    for (const auto& entity : movedScene.entities()) {
      if (entity.meshRenderer) {
        foundMovedModel = fs::path(entity.meshRenderer->assetPath) ==
                          movedProject / "Assets" / "Models" / "portable.obj";
      }
      if (entity.material && !entity.material->baseColorTexture.empty()) {
        foundMovedTexture = fs::path(entity.material->baseColorTexture) ==
                            movedProject / "Assets" / "Models" / "albedo.png";
      }
    }
    require(foundMovedModel, "Moved scene must resolve its model under the new project root.");
    require(foundMovedTexture, "Moved scene must resolve its material texture under the new project root.");

    fs::remove_all(root);
    std::cout << "Model importer tests passed: OBJ, glTF 2.0, GLB 2.0, VRML97, X3D Classic and scene reload.\n";
    return 0;
  } catch(const std::exception& exception) {
    std::error_code ignored;
    fs::remove_all(root,ignored);
    std::cerr << "Model importer test failed: " << exception.what() << '\n';
    return 1;
  }
}
