#include "scene/Scene.hpp"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) throw std::runtime_error(message);
}

bool near(float a, float b, float tolerance = 0.002F) {
  return std::abs(a - b) <= tolerance;
}

void requireNear(const glm::vec3& actual, const glm::vec3& expected,
                 const std::string& message) {
  require(near(actual.x, expected.x) && near(actual.y, expected.y) &&
          near(actual.z, expected.z), message);
}

} // namespace

int main() {
  try {
    rage::Scene scene;
    auto& mesh = scene.createEntity("Receiver", rage::EntityKind::Mesh);
    require(mesh.meshRenderer.has_value(), "Receiver mesh component should be created.");

    auto& parent = scene.createEntity("Rotated Light Parent", rage::EntityKind::Empty);
    const auto parentId = parent.id;
    parent.transform.position = {5.0F, 0.0F, 0.0F};
    parent.transform.rotation = {0.0F, 0.0F, 90.0F};

    auto& point = scene.createEntity("Point Light", rage::EntityKind::LocalLight);
    const auto pointId = point.id;
    point.localLight->type = rage::LocalLightType::Point;
    point.transform.position = {2.0F, 3.0F, 4.0F};
    point.localLight->color = {0.8F, 0.6F, 0.4F};
    point.localLight->intensity = 22.0F;
    point.localLight->range = 14.0F;
    point.localLight->castShadows = false;

    auto& spot = scene.createEntity("Spot Light", rage::EntityKind::LocalLight);
    const auto spotId = spot.id;
    spot.localLight->type = rage::LocalLightType::Spot;
    spot.localLight->direction = {0.0F, -1.0F, 0.0F};
    spot.localLight->innerConeDegrees = 15.0F;
    spot.localLight->outerConeDegrees = 28.0F;
    spot.localLight->castShadows = true;
    spot.transform.position = {1.0F, 0.0F, 0.0F};
    require(scene.setParent(spotId, parentId, false),
            "Spot light should be parented to the transform test entity.");

    auto& pointShadow = scene.createEntity("Point Shadow Light", rage::EntityKind::LocalLight);
    const auto pointShadowId = pointShadow.id;
    pointShadow.localLight->type = rage::LocalLightType::Point;
    pointShadow.localLight->intensity = 30.0F;
    pointShadow.localLight->range = 8.0F;
    pointShadow.localLight->castShadows = true;

    auto* pointEntity = scene.findEntity(pointId);
    require(pointEntity && pointEntity->localLight.has_value(),
            "Point light should remain addressable after more entities are added.");
    pointEntity->localLight->intensity = -5.0F;
    pointEntity->localLight->range = 0.0F;
    pointEntity->localLight->direction = {0.0F, 0.0F, 0.0F};
    pointEntity->localLight->color = {2.0F, -1.0F, 0.5F};

    for (int i = 0; i < 20; ++i) {
      auto& extra = scene.createEntity("Extra Light " + std::to_string(i),
                                       rage::EntityKind::LocalLight);
      extra.localLight->intensity = static_cast<float>(i + 1);
    }

    const auto instances = scene.renderInstances();
    require(instances.size() == 1, "The receiver should be the only render instance.");
    require(instances.front().localLights != nullptr,
            "Render instances must share the active local-light collection.");
    require(instances.front().localLights->size() == rage::kMaxLocalLights,
            "The renderer must cap local lights at 16 per scene frame.");

    const auto& packedPoint = instances.front().localLights->at(0);
    require(near(packedPoint.intensity, 0.0F) && near(packedPoint.range, 0.05F),
            "Negative intensity and zero range must be sanitized.");
    require(!packedPoint.castShadows,
            "Point-light shadow preference must be preserved in render data.");
    requireNear(packedPoint.color, glm::vec3(1.0F, 0.0F, 0.5F),
                "Light color channels must be clamped to the supported range.");
    requireNear(packedPoint.direction, glm::vec3(0.0F, -1.0F, 0.0F),
                "Degenerate light directions must fall back to a safe unit vector.");

    const auto& packedShadowPoint = instances.front().localLights->at(2);
    require(packedShadowPoint.type == rage::LocalLightType::Point &&
            packedShadowPoint.castShadows,
            "Point-light shadow preference should be present in the render data.");

    const auto& packedSpot = instances.front().localLights->at(1);
    require(packedSpot.type == rage::LocalLightType::Spot,
            "Spot light type must be preserved.");
    requireNear(packedSpot.position, glm::vec3(5.0F, 1.0F, 0.0F),
                "Local-light positions must include parent transforms.");
    requireNear(packedSpot.direction, glm::vec3(1.0F, 0.0F, 0.0F),
                "Spot direction must follow the owning entity world rotation.");
    require(near(packedSpot.innerConeDegrees, 15.0F) &&
            near(packedSpot.outerConeDegrees, 28.0F),
            "Spot cone settings must survive render-instance collection.");
    require(packedSpot.castShadows,
            "Spot shadow preference must survive render-instance collection.");

    const auto filePath = std::filesystem::temp_directory_path() /
                          "rage_local_light_roundtrip.ragescene";
    std::string error;
    require(scene.save(filePath, &error), "Scene save failed: " + error);
    rage::Scene loaded;
    error.clear();
    require(loaded.load(filePath, &error), "Scene load failed: " + error);
    const auto* loadedPoint = loaded.findEntity(pointId);
    const auto* loadedSpot = loaded.findEntity(spotId);
    const auto* loadedPointShadow = loaded.findEntity(pointShadowId);
    require(loadedPoint && loadedPoint->localLight.has_value(),
            "Point light component must survive scene serialization.");
    require(loadedSpot && loadedSpot->localLight.has_value(),
            "Spot light component must survive scene serialization.");
    require(loadedPointShadow && loadedPointShadow->localLight &&
            loadedPointShadow->localLight->castShadows,
            "Point light shadow preference must survive scene serialization.");
    require(loadedSpot->localLight->type == rage::LocalLightType::Spot,
            "Spot type must survive scene serialization.");
    require(!loadedPoint->localLight->castShadows &&
            loadedSpot->localLight->castShadows,
            "Local-light shadow preferences must survive scene serialization.");
    require(near(loadedSpot->localLight->innerConeDegrees, 15.0F) &&
            near(loadedSpot->localLight->outerConeDegrees, 28.0F),
            "Spot cone angles must survive scene serialization.");

    const auto loadedInstances = loaded.renderInstances();
    require(loadedInstances.size() == 1 && loadedInstances.front().localLights &&
            loadedInstances.front().localLights->size() == rage::kMaxLocalLights,
            "Loaded scene must preserve the bounded local-light render list.");
    require(near(loadedInstances.front().localLights->front().range, 0.05F),
            "Deserialized local-light parameters must be sanitized.");

    std::filesystem::remove(filePath);
    std::cout << "RAGE local-light tests passed.\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "RAGE local-light tests failed: " << exception.what() << '\n';
    return 1;
  }
}
