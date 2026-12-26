#pragma once

#include "assets/AssetDependencyResolver.hpp"
#include "assets/AssetProjectManager.hpp"
#include "audio/AudioSystem.hpp"
#include "render/Camera.hpp"
#include "render/CloudSettings.hpp"
#include "render/ShadowSettings.hpp"
#include "render/ScreenSpaceSettings.hpp"
#include "scene/Scene.hpp"
#include "editor/PlayMode.hpp"
#include "scripting/ScriptSystem.hpp"
#include "ui/UiSystem.hpp"

#include <cstdint>
#include <string>
#include <vector>
#include <optional>
#include <array>
#include <filesystem>

namespace rage {

class EditorLayer final {
public:
  bool initialize();
  void render(Scene& scene, const Camera& camera, AudioSystem& audio, ScriptSystem& scripts);
  void saveCurrentProject(const Scene& scene);

  [[nodiscard]] bool isPlaying() const noexcept { return playModeSession_.isPlaying(); }
  [[nodiscard]] bool consumePlayRequest() noexcept {
    const bool requested = playRequestPending_;
    playRequestPending_ = false;
    return requested;
  }
  [[nodiscard]] bool consumeStopRequest() noexcept {
    const bool requested = stopRequestPending_;
    stopRequestPending_ = false;
    return requested;
  }
  void beginPlayMode(Scene& scene);
  void stopPlayMode(Scene& scene, AudioSystem* audio = nullptr);

  [[nodiscard]] bool hasOpenProject() const noexcept { return projectLoaded_; }
  [[nodiscard]] bool projectManagerOpen() const noexcept { return projectManagerOpen_; }
  [[nodiscard]] const std::filesystem::path& activeProjectPath() const noexcept { return activeProjectPath_; }

  [[nodiscard]] bool viewportHovered() const { return viewportHovered_; }
  [[nodiscard]] bool viewportInputAllowed() const;
  [[nodiscard]] float viewportAspect() const { return viewportAspect_; }
  [[nodiscard]] const glm::vec4& viewportRect() const { return viewportRect_; }
  [[nodiscard]] std::uint64_t selectedEntity() const { return selectedEntity_; }
  [[nodiscard]] float exposureEv() const { return exposureEv_; }
  [[nodiscard]] const render::ShadowSettings& shadowSettings() const { return shadowSettings_; }
  [[nodiscard]] const render::ScreenSpaceSettings& screenSpaceSettings() const { return screenSpaceSettings_; }
  [[nodiscard]] const render::VolumetricCloudSettings& cloudSettings() const { return cloudSettings_; }

private:
  enum class GizmoMode { Translate, Rotate, Scale };
  enum class GizmoAxis { None, X, Y, Z };
  enum class GizmoPlane { None, XY, XZ, YZ };
  enum class TransformSpace { World, Local };

  struct EditorCommand {
    SceneSnapshot before;
    SceneSnapshot after;
    std::string label;
  };

  struct EditorPlaySnapshot {
    UiCanvas uiCanvas;
    std::uint64_t selectedUiElement{0};
    float uiScale{1.0F};
    float audioPreviewVolume{0.8F};
    float exposureEv{0.0F};
    render::ShadowSettings shadowSettings{};
    render::ScreenSpaceSettings screenSpaceSettings{};
    render::VolumetricCloudSettings cloudSettings{};
  };

  void renderToolbar(Scene&, AudioSystem&);
  void renderProjectManager(Scene&);
  void renderUiDesigner();
  void renderHierarchy(Scene&, AudioSystem&, ScriptSystem&, float, float);
  void renderScriptEditor(Scene&, ScriptSystem&);
  void renderScriptConsole(ScriptSystem&);
  void renderInspector(Scene&, float, float, float);
  void renderViewport(Scene&, const Camera&, float, float, float, float);
  void renderContentBrowser(Scene&, float, float, float, float);
  void saveScene(const Scene&);
  void loadScene(Scene&);
  void recordCommand(Scene&, const SceneSnapshot&, std::string label);
  void applySceneSnapshot(Scene&, const SceneSnapshot&);
  void loadRecentProjects();
  void saveRecentProjects() const;
  bool createNewProject(Scene&);
  bool openProject(Scene&, const std::filesystem::path& manifestPath);
  void saveProjectSettings();
  void saveUiCanvas();
  void loadUiCanvas();
  void loadProjectSettings();
  void addRecentProject(const std::filesystem::path& manifestPath);
  [[nodiscard]] std::filesystem::path recentProjectsFile() const;

  std::uint64_t selectedEntity_{0};
  std::string statusMessage_{"Workspace ready"};
  std::string scenePath_{"Assets/Scenes/Main.ragescene"};
  std::filesystem::path activeProjectPath_;
  std::vector<std::filesystem::path> recentProjects_;
  std::array<char, 128> newProjectName_{};
  std::array<char, 512> newProjectLocation_{};
  std::string projectManagerStatus_;
  std::string audioPreviewPath_;
  bool audioLooping_{false};
  float uiScale_{1.0F};
  float audioPreviewVolume_{0.8F};
  UiCanvas uiCanvas_;
  std::uint64_t selectedUiElement_{0};
  std::array<char, 256> uiElementTextBuffer_{};
  std::array<char, 65536> scriptEditorBuffer_{};
  std::filesystem::path scriptEditorPath_;
  std::string scriptEditorStatus_;
  bool scriptEditorVisible_{false};
  bool scriptConsoleVisible_{false};
  bool uiDesignerVisible_{false};
  bool uiDesignerDragging_{false};
  bool uiGridSnap_{true};
  bool uiPreviewInteraction_{false};
  float uiGridSize_{10.0F};
  glm::vec2 uiDragOffset_{0.0F};
  bool projectManagerOpen_{true};
  bool projectLoaded_{false};
  int activeAssetTab_{0};
  AssetProjectManager assetProjectManager_;
  std::filesystem::path pendingModelFile_;
  std::filesystem::path pendingAssetRoot_;
  AssetDependencyReport pendingDependencyReport_;
  std::string pendingDependencyError_;
  bool pendingDependenciesReady_{false};
  bool dependencyPreviewOpen_{false};
  float viewportAspect_{16.0F / 9.0F};
  glm::vec4 viewportRect_{0.0F};

  GizmoMode gizmoMode_{GizmoMode::Translate};
  GizmoAxis gizmoDragAxis_{GizmoAxis::None};
  GizmoPlane gizmoDragPlane_{GizmoPlane::None};
  TransformSpace transformSpace_{TransformSpace::World};
  std::uint64_t gizmoStartEntityId_{0};
  glm::vec3 gizmoStartPosition_{0.0F};
  glm::vec3 gizmoStartWorldPosition_{0.0F};
  glm::vec3 gizmoLocalCenter_{0.0F};
  glm::vec3 gizmoStartRotation_{0.0F};
  glm::vec3 gizmoStartScale_{1.0F};
  glm::vec3 gizmoWorldAxis_{0.0F};
  glm::vec3 gizmoWorldAxisB_{0.0F};
  glm::vec3 gizmoPlaneNormal_{0.0F, 1.0F, 0.0F};
  glm::vec3 gizmoStartPlaneHit_{0.0F};
  int gizmoPlaneAxisA_{0};
  int gizmoPlaneAxisB_{1};
  glm::vec2 gizmoScreenAxis_{0.0F};
  glm::vec2 gizmoStartMouse_{0.0F, 0.0F};
  glm::vec2 gizmoCenterScreen_{0.0F, 0.0F};
  float gizmoWorldLength_{1.0F};
  float gizmoScreenLength_{1.0F};
  float gizmoStartAngle_{0.0F};
  bool gizmoDragging_{false};
  bool snapEnabled_{false};
  float moveSnapStep_{0.5F};
  float rotationSnapStep_{15.0F};
  float scaleSnapStep_{0.1F};
  float exposureEv_{0.0F};
  render::ShadowSettings shadowSettings_{};
  render::ScreenSpaceSettings screenSpaceSettings_{};
  render::VolumetricCloudSettings cloudSettings_{};
  SceneSnapshot gizmoBeforeSnapshot_;
  SceneSnapshot inspectorBeforeSnapshot_;
  bool inspectorEditActive_{false};
  std::vector<EditorCommand> undoHistory_;
  std::vector<EditorCommand> redoHistory_;
  PlayModeSession playModeSession_;
  std::optional<EditorPlaySnapshot> editorPlaySnapshot_;
  bool playRequestPending_{false};
  bool stopRequestPending_{false};

  bool viewportHovered_{false};
  bool selectionInitialized_{false};
  bool initialized_{false};
};

} // namespace rage
