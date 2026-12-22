#include "scene/Scene.hpp"

#include <glm/geometric.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) throw std::runtime_error(message);
}

const rage::Entity* findEntity(const rage::Scene& scene, const std::string& name) {
  for (const auto& entity : scene.entities()) {
    if (entity.name == name) return &entity;
  }
  return nullptr;
}

bool finite(float value) {
  return std::isfinite(value);
}

} // namespace

int main(int argc, char** argv) {
  try {
    require(argc == 2, "Expected the path to PhotographicBenchmark.ragescene.");
    const std::filesystem::path scenePath = std::filesystem::u8path(argv[1]);
    require(std::filesystem::is_regular_file(scenePath),
            "Photographic benchmark scene file is missing.");

    const auto projectRoot = scenePath.parent_path().parent_path().parent_path();
    const auto manifestPath = projectRoot / "RAGEProject.json";
    const auto editorSettingsPath = projectRoot / "Config" / "EditorSettings.json";
    require(std::filesystem::is_regular_file(manifestPath),
            "Photographic benchmark project manifest is missing.");
    require(std::filesystem::is_regular_file(editorSettingsPath),
            "Photographic benchmark editor settings are missing.");

    nlohmann::json manifest;
    {
      std::ifstream input(manifestPath, std::ios::binary);
      require(static_cast<bool>(input), "Could not open the benchmark project manifest.");
      input >> manifest;
    }
    require(manifest.value("engineVersion", std::string{}) == "0.24.0",
            "Benchmark project must identify itself as RAGE 0.24.0.");
    require(manifest.value("startupScene", std::string{}) ==
              "Assets/Scenes/PhotographicBenchmark.ragescene",
            "Benchmark manifest must open the photographic reference scene.");

    nlohmann::json editorSettings;
    {
      std::ifstream input(editorSettingsPath, std::ios::binary);
      require(static_cast<bool>(input), "Could not open benchmark editor settings.");
      input >> editorSettings;
    }
    require(editorSettings.value("environmentIblQuality", 99U) == 1U &&
            editorSettings.value("environmentHdrPath", std::string("invalid")) == "",
            "Benchmark must use the portable procedural atmosphere and Balanced IBL by default.");
    const auto cloudSettings = editorSettings.value("clouds", nlohmann::json::object());
    require(cloudSettings.value("enabled", false) &&
            cloudSettings.value("quality", 99U) == 1U,
            "Benchmark project must enable Medium-quality volumetric clouds.");

    rage::Scene scene;
    std::string error;
    require(scene.load(scenePath, &error),
            "Photographic benchmark scene failed to load: " + error);
    require(scene.entities().size() == 19U,
            "Benchmark scene should contain 19 named test entities, including local lights.");

    const auto instances = scene.renderInstances();
    require(instances.size() == 15U,
            "Benchmark scene should produce 15 renderable built-in mesh instances.");
    require(instances.front().localLights &&
            instances.front().localLights->size() == 2U,
            "Benchmark must expose one Point Light and one Spot Light to every render instance.");

    for (const auto& entity : scene.entities()) {
      if (!entity.meshRenderer) continue;
      require(entity.meshRenderer->geometry != nullptr,
              "Built-in mesh did not resolve: " + entity.name);
      require(!entity.meshRenderer->geometry->vertices.empty() &&
              !entity.meshRenderer->geometry->indices.empty(),
              "Benchmark mesh has no geometry: " + entity.name);
      require(entity.material.has_value(),
              "Renderable benchmark entity has no material: " + entity.name);
      const auto& material = *entity.material;
      require(finite(material.metallic) && material.metallic >= 0.0F &&
              material.metallic <= 1.0F,
              "Material metallic value is invalid: " + entity.name);
      require(finite(material.roughness) && material.roughness >= 0.02F &&
              material.roughness <= 1.0F,
              "Material roughness value is invalid: " + entity.name);
      require(finite(material.clearcoat) && material.clearcoat >= 0.0F &&
              material.clearcoat <= 1.0F,
              "Material clearcoat value is invalid: " + entity.name);
      require(finite(material.wetness) && material.wetness >= 0.0F &&
              material.wetness <= 1.0F,
              "Material wetness value is invalid: " + entity.name);
      for (const auto& vertex : entity.meshRenderer->geometry->vertices) {
        require(finite(vertex.position.x) && finite(vertex.position.y) &&
                finite(vertex.position.z) && finite(vertex.normal.x) &&
                finite(vertex.normal.y) && finite(vertex.normal.z),
                "Built-in geometry contains non-finite vertex data: " + entity.name);
      }
    }

    const auto* ground = findEntity(scene, "Ground | Weathered Concrete");
    const auto* waterProxy = findEntity(scene, "Pool Surface | Clearcoat Reflection Proxy");
    const auto* chrome = findEntity(scene, "Metal | Polished Chrome");
    const auto* ceramic = findEntity(scene, "Dielectric | Glazed Ceramic");
    const auto* emission = findEntity(scene, "Emission | Cyan Calibration Marker");
    const auto* sun = findEntity(scene, "Sun | Warm Directional Key");
    const auto* camera = findEntity(scene, "Benchmark Camera | Reference Framing");
    const auto* pointLight = findEntity(scene, "Point | Pool Accent");
    const auto* spotLight = findEntity(scene, "Spot | Warm Key");

    require(ground && ground->material &&
            ground->material->roughness > 0.85F &&
            ground->material->dustAmount > 0.2F,
            "Weathered concrete sample must retain its rough and dusty material values.");
    require(waterProxy && waterProxy->material &&
            waterProxy->material->clearcoat > 0.9F &&
            waterProxy->material->wetness > 0.9F,
            "Pool reflection proxy must retain its wet clearcoat response.");
    require(chrome && chrome->material &&
            chrome->material->metallic > 0.95F &&
            chrome->material->roughness < 0.08F,
            "Chrome sample must remain fully metallic and highly polished.");
    require(ceramic && ceramic->material &&
            ceramic->material->metallic < 0.05F &&
            ceramic->material->clearcoat > 0.8F,
            "Glazed ceramic sample must remain dielectric with a clearcoat layer.");
    require(emission && emission->material &&
            emission->material->emissiveStrength > 1.0F,
            "Emissive calibration marker must retain its emissive strength.");
    require(sun && sun->directionalLight &&
            sun->directionalLight->castShadows &&
            glm::length(sun->directionalLight->direction) > 0.5F,
            "Benchmark needs a valid shadow-casting directional sun.");
    require(camera && camera->camera && camera->camera->primary,
            "Benchmark reference camera component is missing.");
    require(pointLight && pointLight->localLight &&
            pointLight->localLight->type == rage::LocalLightType::Point &&
            pointLight->localLight->range > 0.0F &&
            !pointLight->localLight->castShadows,
            "Benchmark pool accent Point Light is missing or invalid.");
    require(spotLight && spotLight->localLight &&
            spotLight->localLight->type == rage::LocalLightType::Spot &&
            spotLight->localLight->outerConeDegrees >
              spotLight->localLight->innerConeDegrees &&
            spotLight->localLight->castShadows,
            "Benchmark warm Spot Light is missing or has invalid cone angles or shadow casting.");

    const auto roundTripPath = std::filesystem::temp_directory_path() /
      "rage_photographic_benchmark_roundtrip.ragescene";
    require(scene.save(roundTripPath, &error),
            "Benchmark scene could not be serialized: " + error);

    rage::Scene roundTrip;
    require(roundTrip.load(roundTripPath, &error),
            "Benchmark scene could not be reloaded after serialization: " + error);
    std::error_code cleanupError;
    std::filesystem::remove(roundTripPath, cleanupError);

    require(roundTrip.entities().size() == scene.entities().size(),
            "Benchmark scene entity count changed after round-trip serialization.");
    require(roundTrip.renderInstances().size() == instances.size(),
            "Benchmark renderable mesh count changed after round-trip serialization.");

    const auto* roundTripChrome = findEntity(roundTrip, "Metal | Polished Chrome");
    const auto* roundTripPoint = findEntity(roundTrip, "Point | Pool Accent");
    const auto* roundTripSpot = findEntity(roundTrip, "Spot | Warm Key");
    require(roundTripPoint && roundTripPoint->localLight &&
            roundTripPoint->localLight->type == rage::LocalLightType::Point &&
            !roundTripPoint->localLight->castShadows &&
            roundTripSpot && roundTripSpot->localLight &&
            roundTripSpot->localLight->type == rage::LocalLightType::Spot,
            "Point and Spot Lights must survive benchmark scene serialization.");
    require(roundTrip.renderInstances().front().localLights &&
            roundTrip.renderInstances().front().localLights->size() == 2U,
            "Round-tripped benchmark must retain both local render lights.");
    require(roundTripChrome && roundTripChrome->material &&
            std::abs(roundTripChrome->material->roughness -
                     chrome->material->roughness) < 0.0001F,
            "PBR material values did not survive benchmark scene round-trip.");

    std::cout << "PASS: photographic benchmark scene load, built-in geometry, PBR validation and round-trip serialization\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "FAIL: " << exception.what() << '\n';
    return 1;
  }
}
