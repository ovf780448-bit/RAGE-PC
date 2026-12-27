#pragma once

#include <glm/glm.hpp>
#include "render/SkySettings.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rage {

enum class EntityKind : std::uint8_t {
  Mesh = 0,
  Empty = 1,
  Camera = 2,
  DirectionalLight = 3
};

struct TransformComponent {
  // Local transform relative to parentId; root entities are in world space.
  glm::vec3 position{0.0F};
  glm::vec3 rotation{0.0F};
  glm::vec3 scale{1.0F};
};

struct MeshVertex {
  glm::vec3 position{0.0F};
  glm::vec3 color{1.0F};
  glm::vec3 normal{0.0F, 1.0F, 0.0F};
  glm::vec2 texCoord{0.0F};
  glm::vec4 tangent{1.0F, 0.0F, 0.0F, 1.0F};
};

struct MeshGeometry {
  std::vector<MeshVertex> vertices;
  std::vector<std::uint32_t> indices;
  glm::vec3 boundsMin{0.0F};
  glm::vec3 boundsMax{0.0F};
};

struct MeshRendererComponent {
  std::string assetPath;
  std::uint32_t assetMeshIndex{0};
  std::shared_ptr<MeshGeometry> geometry;
  glm::vec3 tint{1.0F};
  bool castShadows{true};
  bool receiveShadows{true};
};

enum class ShadingModel : std::uint8_t { Pbr = 0, Toon = 1, Unlit = 2 };

struct MaterialComponent {
  ShadingModel shadingModel{ShadingModel::Pbr};
  glm::vec4 baseColor{0.78F, 0.80F, 0.86F, 1.0F};
  float metallic{0.0F};
  float roughness{0.75F};
  float ambientOcclusion{1.0F};
  glm::vec3 emissiveColor{0.0F};
  float emissiveStrength{0.0F};
  float clearcoat{0.0F};
  float clearcoatRoughness{0.1F};
  float wetness{0.0F};
  float dustAmount{0.0F};
  std::string baseColorTexture;
  std::string normalTexture;
  std::string metallicRoughnessTexture;
  std::string occlusionTexture;
  std::string emissiveTexture;
};

struct CameraComponent {
  float fieldOfView{60.0F};
  float nearClip{0.1F};
  float farClip{1000.0F};
  bool primary{false};
};

struct DirectionalLightComponent {
  glm::vec3 direction{-0.4F, -1.0F, -0.3F};
  glm::vec3 color{1.0F};
  float intensity{1.0F};
  bool castShadows{true};
};

struct PointLightComponent {
  glm::vec3 color{1.0F};
  float intensity{45.0F};
  float range{12.0F};
  bool castShadows{true};
  float shadowBias{0.02F};
  float shadowRadiusTexels{1.5F};
  std::uint32_t shadowSamples{16U};
};

inline constexpr std::uint32_t kMaxScenePointLights = 4U;

struct PointLightRenderData {
  glm::vec3 position{0.0F};
  glm::vec3 color{1.0F};
  float intensity{0.0F};
  float range{0.0F};
  bool castShadows{false};
  float shadowBias{0.02F};
  float shadowRadiusTexels{1.5F};
  std::uint32_t shadowSamples{16U};
};

struct SpotLightComponent {
  glm::vec3 color{1.0F};
  float intensity{50.0F};
  float range{18.0F};
  float innerConeDegrees{15.0F};
  float outerConeDegrees{30.0F};
};

inline constexpr std::uint32_t kMaxSceneSpotLights = 4U;

struct SpotLightRenderData {
  glm::vec3 position{0.0F};
  glm::vec3 direction{0.0F, 0.0F, -1.0F};
  glm::vec3 color{1.0F};
  float intensity{0.0F};
  float range{0.0F};
  float innerConeCos{0.9659258F};
  float outerConeCos{0.8660254F};
};

struct ScriptComponent {
  std::string assetPath;
  bool enabled{true};
};

struct RigidBodyComponent {
  float mass{1.0F};
  float radius{0.5F};
  float restitution{0.05F};
  glm::vec3 velocity{0.0F};
  bool dynamic{true};
};

struct Entity {
  std::uint64_t id{0};
  std::string name;
  EntityKind kind{EntityKind::Mesh};
  TransformComponent transform;
  std::uint64_t parentId{0};
  bool visible{true};
  std::optional<MeshRendererComponent> meshRenderer;
  std::optional<MaterialComponent> material;
  std::optional<CameraComponent> camera;
  std::optional<DirectionalLightComponent> directionalLight;
  std::optional<PointLightComponent> pointLight;
  std::optional<SpotLightComponent> spotLight;
  std::optional<RigidBodyComponent> rigidBody;
  std::optional<ScriptComponent> script;
};

struct RenderInstance {
  glm::mat4 model{1.0F};
  std::uint64_t entityId{0};
  std::shared_ptr<const MeshGeometry> mesh;
  MaterialComponent material;
  DirectionalLightComponent directionalLight;
  bool castShadows{true};
  bool receiveShadows{true};
  std::array<PointLightRenderData, kMaxScenePointLights> pointLights{};
  std::uint32_t pointLightCount{0U};
  std::array<SpotLightRenderData, kMaxSceneSpotLights> spotLights{};
  std::uint32_t spotLightCount{0U};
};

struct SceneSnapshot {
  std::vector<Entity> entities;
  std::uint64_t nextId{1};
  render::SkySettings skySettings;
};

class Scene final {
public:
  Entity& createEntity(std::string name, EntityKind kind = EntityKind::Mesh);
  bool destroyEntity(std::uint64_t id);
  Entity* findEntity(std::uint64_t id);
  const Entity* findEntity(std::uint64_t id) const;
  [[nodiscard]] const std::vector<Entity>& entities() const { return entities_; }
  [[nodiscard]] render::SkySettings& skySettings() noexcept { return skySettings_; }
  [[nodiscard]] const render::SkySettings& skySettings() const noexcept { return skySettings_; }
  [[nodiscard]] std::vector<RenderInstance> renderInstances() const;

  [[nodiscard]] glm::mat4 localMatrix(std::uint64_t id) const;
  [[nodiscard]] glm::mat4 worldMatrix(std::uint64_t id) const;
  [[nodiscard]] glm::vec3 worldPosition(std::uint64_t id) const;
  [[nodiscard]] std::vector<std::uint64_t> childrenOf(std::uint64_t parentId) const;
  bool setParent(std::uint64_t childId, std::uint64_t parentId, bool keepWorldTransform = true);

  [[nodiscard]] SceneSnapshot snapshot() const;
  void restore(const SceneSnapshot& snapshot);

  bool importObj(const std::filesystem::path& path, std::string* error = nullptr);
  bool importModel(const std::filesystem::path& path, std::string* error = nullptr);
  bool save(const std::filesystem::path& path, std::string* error = nullptr) const;
  bool load(const std::filesystem::path& path, std::string* error = nullptr);

private:
  [[nodiscard]] glm::mat4 worldMatrixRecursive(
    std::uint64_t id, std::vector<std::uint64_t>& visiting, unsigned int depth) const;
  std::vector<Entity> entities_;
  std::uint64_t nextId_{1};
  render::SkySettings skySettings_{};
};

} // namespace rage
