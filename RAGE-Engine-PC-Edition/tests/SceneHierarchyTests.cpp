#include "scene/Scene.hpp"
#include "editor/PlayMode.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) throw std::runtime_error(message);
}

bool near(float a, float b, float tolerance = 0.001F) {
  return std::abs(a - b) <= tolerance;
}

void requireNear(const glm::vec3& actual, const glm::vec3& expected,
                 const std::string& message) {
  require(near(actual.x, expected.x) && near(actual.y, expected.y) &&
          near(actual.z, expected.z), message);
}

void requireNear(const glm::vec4& actual, const glm::vec4& expected,
                 const std::string& message) {
  require(near(actual.x, expected.x) && near(actual.y, expected.y) &&
          near(actual.z, expected.z) && near(actual.w, expected.w), message);
}

} // namespace

int main() {
  try {
    rage::Scene scene;

    auto& parent = scene.createEntity("Parent", rage::EntityKind::Empty);
    const std::uint64_t parentId = parent.id;
    parent.transform.position = {10.0F, 2.0F, -4.0F};
    parent.transform.rotation = {0.0F, 35.0F, 0.0F};
    parent.transform.scale = {2.0F, 2.0F, 2.0F};

    auto& child = scene.createEntity("Child Mesh", rage::EntityKind::Mesh);
    require(child.meshRenderer.has_value(), "Mesh entities must receive a Mesh Renderer component.");
    require(child.material.has_value(), "Mesh entities must receive a Material component.");

    child.transform.position = {1.0F, 0.5F, -2.0F};
    const std::uint64_t childId = child.id;
    const glm::vec3 worldBeforeParenting = scene.worldPosition(childId);

    require(scene.setParent(childId, parentId, true), "Parent assignment should succeed.");
    require(scene.findEntity(childId)->parentId == parentId,
            "Child should store the parent entity ID.");
    requireNear(scene.worldPosition(childId), worldBeforeParenting,
                "Reparenting must preserve world position.");

    scene.findEntity(parentId)->transform.position += glm::vec3(3.0F, 0.0F, 0.0F);
    const glm::vec3 worldAfterParentMove = scene.worldPosition(childId);
    require(!near(worldAfterParentMove.x, worldBeforeParenting.x),
            "Moving the parent must move the child in world space.");

    require(!scene.setParent(parentId, childId, true),
            "Parenting an entity to its descendant must be rejected.");
    require(!scene.setParent(childId, childId, true),
            "Parenting an entity to itself must be rejected.");

    require(scene.setParent(childId, 0, true), "Unparenting should succeed.");
    requireNear(scene.worldPosition(childId), worldAfterParentMove,
                "Unparenting must preserve world position.");

    // Re-attach and verify that deleting the parent safely promotes its child.
    require(scene.setParent(childId, parentId, true), "Second parent assignment should succeed.");
    const glm::vec3 worldBeforeDelete = scene.worldPosition(childId);
    require(scene.destroyEntity(parentId), "Deleting the parent should succeed.");
    const rage::Entity* promotedChild = scene.findEntity(childId);
    require(promotedChild && promotedChild->parentId == 0,
            "Child should become a root after deleting its only parent.");
    requireNear(scene.worldPosition(childId), worldBeforeDelete,
                "Deleting a parent must preserve the child's world transform.");

    // OBJ UVs and tangent basis must survive import and be usable for normal mapping.
    const auto objPath = std::filesystem::temp_directory_path() / "rage_obj_uv_tangent_test.obj";
    {
      std::ofstream obj(objPath);
      obj << "v 0 0 0\n" << "v 1 0 0\n" << "v 0 1 0\n"
             "vt 0 0\n" << "vt 1 0\n" << "vt 0 1\n"
             "vn 0 0 1\n" << "f 1/1/1 2/2/1 3/3/1\n";
      require(static_cast<bool>(obj), "Could not create OBJ UV/tangent test fixture.");
    }
    rage::Scene importScene;
    std::string importError;
    require(importScene.importObj(objPath, &importError), "OBJ UV/tangent import failed: " + importError);
    const auto importedInstances = importScene.renderInstances();
    require(importedInstances.size() == 1 && importedInstances[0].mesh,
            "OBJ import should produce one mesh geometry instance.");
    const auto& importedVertices = importedInstances[0].mesh->vertices;
    require(importedVertices.size() == 3, "OBJ UV test should import three triangle vertices.");
    require(near(importedVertices[0].texCoord.y, 1.0F) &&
            near(importedVertices[1].texCoord.x, 1.0F),
            "OBJ texture coordinates should be loaded and converted to the engine image origin.");
    require(near(importedVertices[0].tangent.x, 1.0F) &&
            std::abs(glm::length(glm::vec3(importedVertices[0].tangent)) - 1.0F) < 0.001F,
            "OBJ importer should generate a normalized tangent basis.");
    std::filesystem::remove(objPath);

    // Invalid face position indices must fail cleanly instead of indexing outside the position array.
    const auto invalidObjPath = std::filesystem::temp_directory_path() / "rage_obj_invalid_position_test.obj";
    {
      std::ofstream obj(invalidObjPath);
      obj << "v 0 0 0\n" << "v 1 0 0\n" << "v 0 1 0\n"
             "vt 0 0\n" << "vn 0 0 1\n"
             "f /1/1 2/1/1 3/1/1\n";
    }
    rage::Scene invalidImportScene;
    importError.clear();
    require(!invalidImportScene.importObj(invalidObjPath, &importError) && !importError.empty(),
            "Malformed OBJ without a position index must return a diagnostic error.");
    std::filesystem::remove(invalidObjPath);

    // Verify current scene serialization keeps hierarchy, Point Lights, layered materials and rigid-body data.
    auto& secondParent = scene.createEntity("Serialization Parent", rage::EntityKind::Empty);
    const std::uint64_t secondParentId = secondParent.id;
    secondParent.transform.position = {-5.0F, 1.0F, 8.0F};
    auto& materialChild = scene.createEntity("Material Child", rage::EntityKind::Mesh);
    materialChild.material->shadingModel = rage::ShadingModel::Toon;
    materialChild.material->metallic = 0.63F;
    materialChild.material->roughness = 0.27F;
    materialChild.material->baseColor = {0.4F, 0.5F, 0.6F, 1.0F};
    materialChild.material->clearcoat = 0.72F;
    materialChild.material->clearcoatRoughness = 0.18F;
    materialChild.material->wetness = 0.45F;
    materialChild.material->dustAmount = 0.23F;
    const std::uint64_t materialChildId = materialChild.id;
    auto& pointLightEntity = scene.createEntity("Point Light", rage::EntityKind::Empty);
    pointLightEntity.transform.position = {1.5F, 2.5F, -3.5F};
    pointLightEntity.pointLight.emplace();
    pointLightEntity.pointLight->color = {0.8F, 0.6F, 0.4F};
    pointLightEntity.pointLight->intensity = 72.0F;
    pointLightEntity.pointLight->range = 24.0F;
    pointLightEntity.pointLight->castShadows = true;
    pointLightEntity.pointLight->shadowBias = 0.035F;
    pointLightEntity.pointLight->shadowRadiusTexels = 2.25F;
    pointLightEntity.pointLight->shadowSamples = 24U;
    const std::uint64_t pointLightId = pointLightEntity.id;
    auto& spotLightParent = scene.createEntity("Spot Light Parent", rage::EntityKind::Empty);
    const std::uint64_t spotLightParentId = spotLightParent.id;
    spotLightParent.transform.position = {5.0F, 2.0F, -1.0F};
    spotLightParent.transform.rotation = {0.0F, 90.0F, 0.0F};
    auto& spotLightEntity = scene.createEntity("Spot Light", rage::EntityKind::Empty);
    const std::uint64_t spotLightId = spotLightEntity.id;
    spotLightEntity.spotLight.emplace();
    spotLightEntity.spotLight->color = {0.25F, 0.65F, 1.0F};
    spotLightEntity.spotLight->intensity = 135.0F;
    spotLightEntity.spotLight->range = 32.0F;
    spotLightEntity.spotLight->innerConeDegrees = 12.0F;
    spotLightEntity.spotLight->outerConeDegrees = 28.0F;
    require(scene.setParent(spotLightId, spotLightParentId, false),
            "Spot Light must support parent-driven aiming transforms.");
    // Creating lights may reallocate the entity vector. Reacquire the
    // mesh entity by stable ID instead of using its invalidated earlier reference.
    auto* serializedMaterialChild = scene.findEntity(materialChildId);
    require(serializedMaterialChild != nullptr, "Material Child must remain in the scene.");
    serializedMaterialChild->rigidBody.emplace();
    serializedMaterialChild->rigidBody->mass = 2.5F;
    serializedMaterialChild->rigidBody->radius = 0.75F;
    serializedMaterialChild->rigidBody->restitution = 0.4F;
    serializedMaterialChild->rigidBody->velocity = {1.0F, 2.0F, 3.0F};
    serializedMaterialChild->rigidBody->dynamic = false;
    require(scene.setParent(materialChildId, secondParentId, true),
            "Serialization test parent assignment should succeed.");

    const auto filePath = std::filesystem::temp_directory_path() /
                          "rage_scene_component_hierarchy_test.ragescene";
    std::string error;
    require(scene.save(filePath, &error), "Scene save failed: " + error);

    rage::Scene loaded;
    error.clear();
    require(loaded.load(filePath, &error), "Scene load failed: " + error);
    const rage::Entity* loadedChild = loaded.findEntity(materialChildId);
    require(loadedChild != nullptr, "Loaded child entity is missing.");
    require(loadedChild->parentId == secondParentId,
            "Parent ID must survive scene serialization.");
    require(loadedChild->meshRenderer.has_value(),
            "Mesh Renderer component must survive scene serialization.");
    require(loadedChild->material.has_value(),
            "Material component must survive scene serialization.");
    require(loadedChild->material->shadingModel == rage::ShadingModel::Toon,
            "Material shading model must survive scene serialization.");
    require(near(loadedChild->material->metallic, 0.63F) &&
            near(loadedChild->material->roughness, 0.27F),
            "PBR material values must survive scene serialization.");
    requireNear(loadedChild->material->baseColor,
                glm::vec4(0.4F, 0.5F, 0.6F, 1.0F),
                "Material base color must survive scene serialization.");
    require(near(loadedChild->material->clearcoat, 0.72F) &&
            near(loadedChild->material->clearcoatRoughness, 0.18F) &&
            near(loadedChild->material->wetness, 0.45F) &&
            near(loadedChild->material->dustAmount, 0.23F),
            "Layered material and weather-response values must survive scene serialization.");
    require(loadedChild->rigidBody.has_value(),
            "Rigid Body component must survive scene serialization.");
    require(near(loadedChild->rigidBody->mass, 2.5F) &&
            near(loadedChild->rigidBody->radius, 0.75F) &&
            near(loadedChild->rigidBody->restitution, 0.4F),
            "Rigid Body parameters must survive scene serialization.");
    requireNear(loadedChild->rigidBody->velocity, glm::vec3(1.0F, 2.0F, 3.0F),
                "Rigid Body velocity must survive scene serialization.");
    require(!loadedChild->rigidBody->dynamic,
            "Rigid Body dynamic flag must survive scene serialization.");

    const rage::Entity* loadedPointLight = loaded.findEntity(pointLightId);
    require(loadedPointLight && loadedPointLight->pointLight.has_value(),
            "Point Light component must survive scene serialization.");
    requireNear(loadedPointLight->pointLight->color, glm::vec3(0.8F, 0.6F, 0.4F),
                "Point Light color must survive scene serialization.");
    require(near(loadedPointLight->pointLight->intensity, 72.0F) &&
            near(loadedPointLight->pointLight->range, 24.0F) &&
            near(loadedPointLight->pointLight->shadowBias, 0.035F) &&
            near(loadedPointLight->pointLight->shadowRadiusTexels, 2.25F) &&
            loadedPointLight->pointLight->shadowSamples == 24U &&
            loadedPointLight->pointLight->castShadows,
            "Point Light photometric and shadow properties must survive scene serialization.");

    const auto pointLightRenderInstances = loaded.renderInstances();
    require(!pointLightRenderInstances.empty() &&
            pointLightRenderInstances.front().pointLightCount == 1U,
            "Visible mesh render instances must receive the scene's bounded point-light list.");
    requireNear(pointLightRenderInstances.front().pointLights[0].position,
                glm::vec3(1.5F, 2.5F, -3.5F),
                "Point Light render data must use its world-space transform.");
    require(near(pointLightRenderInstances.front().pointLights[0].intensity, 72.0F) &&
            near(pointLightRenderInstances.front().pointLights[0].range, 24.0F),
            "Point Light render data must preserve sanitized intensity and range.");

    const rage::Entity* loadedSpotLight = loaded.findEntity(spotLightId);
    require(loadedSpotLight && loadedSpotLight->spotLight.has_value(),
            "Spot Light component must survive scene serialization.");
    require(loadedSpotLight->parentId == spotLightParentId,
            "Spot Light hierarchy must survive scene serialization.");
    requireNear(loadedSpotLight->spotLight->color, glm::vec3(0.25F, 0.65F, 1.0F),
                "Spot Light color must survive scene serialization.");
    require(near(loadedSpotLight->spotLight->intensity, 135.0F) &&
            near(loadedSpotLight->spotLight->range, 32.0F) &&
            near(loadedSpotLight->spotLight->innerConeDegrees, 12.0F) &&
            near(loadedSpotLight->spotLight->outerConeDegrees, 28.0F),
            "Spot Light range, intensity and cone angles must survive scene serialization.");
    require(!pointLightRenderInstances.empty() &&
            pointLightRenderInstances.front().spotLightCount == 1U,
            "Visible mesh render instances must receive the bounded spot-light list.");
    const auto& spotRenderData = pointLightRenderInstances.front().spotLights[0];
    requireNear(spotRenderData.position, glm::vec3(5.0F, 2.0F, -1.0F),
                "Spot Light render data must use its parent-composed world position.");
    requireNear(spotRenderData.direction, glm::vec3(-1.0F, 0.0F, 0.0F),
                "Spot Light direction must follow the transformed local -Z axis.");
    require(near(spotRenderData.intensity, 135.0F) && near(spotRenderData.range, 32.0F) &&
            near(spotRenderData.innerConeCos, std::cos(glm::radians(12.0F))) &&
            near(spotRenderData.outerConeCos, std::cos(glm::radians(28.0F))),
            "Spot Light GPU-ready data must preserve photometry and convert cone angles to cosines.");

    // Play Mode must discard runtime mutations and restore the authored edit scene.
    rage::Scene playScene;
    auto& authoredEntity = playScene.createEntity("Authored Player", rage::EntityKind::Empty);
    const std::uint64_t authoredEntityId = authoredEntity.id;
    authoredEntity.transform.position = {3.0F, 1.0F, -2.0F};
    authoredEntity.rigidBody.emplace();
    authoredEntity.rigidBody->velocity = {0.0F, 1.5F, 0.0F};
    playScene.skySettings().useTimePalette = false;
    playScene.skySettings().setZenithColor({0.12F, 0.34F, 0.56F});
    const std::uint64_t authoredNextId = playScene.snapshot().nextId;

    rage::PlayModeSession playSession;
    require(playSession.begin(playScene), "Play Mode should capture the edit scene once.");
    require(playSession.isPlaying(), "Play Mode session should report the running state.");
    require(!playSession.begin(playScene), "Starting an active Play Mode session must not replace its snapshot.");

    auto* runtimeEntity = playScene.findEntity(authoredEntityId);
    require(runtimeEntity != nullptr, "Authored entity must be present at Play Mode entry.");
    runtimeEntity->transform.position = {-20.0F, 8.0F, 17.0F};
    runtimeEntity->rigidBody->velocity = {9.0F, 0.0F, -4.0F};
    playScene.skySettings().setZenithColor({0.9F, 0.1F, 0.2F});
    require(playScene.destroyEntity(authoredEntityId),
            "Runtime is allowed to destroy entities while Play Mode is active.");
    const auto& transientRuntimeEntity =
      playScene.createEntity("Runtime Spawn", rage::EntityKind::Empty);
    const std::uint64_t transientRuntimeEntityId = transientRuntimeEntity.id;

    require(playSession.stop(playScene), "Stopping Play Mode should restore the edit snapshot.");
    require(!playSession.isPlaying(), "Play Mode must return to edit state after stopping.");
    const rage::Entity* restoredAuthoredEntity = playScene.findEntity(authoredEntityId);
    require(restoredAuthoredEntity != nullptr,
            "Stopping Play Mode must restore authored entities destroyed at runtime.");
    requireNear(restoredAuthoredEntity->transform.position, {3.0F, 1.0F, -2.0F},
                "Stopping Play Mode must restore authored transforms.");
    require(restoredAuthoredEntity->rigidBody.has_value(),
            "Stopping Play Mode must restore authored components.");
    requireNear(restoredAuthoredEntity->rigidBody->velocity, {0.0F, 1.5F, 0.0F},
                "Stopping Play Mode must restore saved rigid-body velocity.");
    require(playScene.findEntity(transientRuntimeEntityId) == nullptr,
            "Stopping Play Mode must remove entities spawned at runtime.");
    requireNear(playScene.skySettings().zenithColorSrgb, {0.12F, 0.34F, 0.56F},
                "Stopping Play Mode must restore environment and sky settings.");
    require(playScene.snapshot().nextId == authoredNextId,
            "Stopping Play Mode must restore the scene entity-ID allocator.");
    require(!playSession.stop(playScene),
            "Stopping an inactive Play Mode session must be a safe no-op.");

    std::filesystem::remove(filePath);
    std::cout << "RAGE scene hierarchy/component tests passed.\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "RAGE scene tests failed: " << exception.what() << '\n';
    return 1;
  }
}
