#include "editor/EditorLayer.hpp"
#include "assets/AssetCooker.hpp"
#include "scene/PrimitiveMeshes.hpp"

#include <imgui.h>
#include <GLFW/glfw3.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <limits>
#include <stdexcept>
#include <vector>
#include <optional>
#include <string_view>
#include <utility>
#include <fstream>
#include <nlohmann/json.hpp>
#include <shlobj.h>

namespace rage {
namespace {

constexpr ImGuiWindowFlags Panel = ImGuiWindowFlags_NoCollapse;

constexpr float kPi = 3.14159265358979323846F;

const char* kindLabel(EntityKind kind) {
  switch (kind) {
    case EntityKind::Mesh: return "Mesh";
    case EntityKind::Empty: return "Empty";
    case EntityKind::Camera: return "Camera";
    case EntityKind::DirectionalLight: return "Directional Light";
  }
  return "Unknown";
}

void setTheme() {
  ImGui::StyleColorsDark();
  auto& style = ImGui::GetStyle();
  style.WindowRounding = 5.0F;
  style.ChildRounding = 4.0F;
  style.FrameRounding = 4.0F;
  style.PopupRounding = 4.0F;
  style.ScrollbarRounding = 5.0F;
  style.GrabRounding = 4.0F;
  style.WindowPadding = {11.0F, 9.0F};
  style.FramePadding = {8.0F, 5.0F};
  style.ItemSpacing = {8.0F, 7.0F};

  auto* colors = style.Colors;
  colors[ImGuiCol_WindowBg] = {0.055F, 0.065F, 0.085F, 0.97F};
  colors[ImGuiCol_ChildBg] = {0.045F, 0.052F, 0.070F, 1.0F};
  colors[ImGuiCol_TitleBg] = {0.075F, 0.085F, 0.115F, 1.0F};
  colors[ImGuiCol_TitleBgActive] = {0.105F, 0.125F, 0.170F, 1.0F};
  colors[ImGuiCol_Header] = {0.22F, 0.17F, 0.40F, 0.85F};
  colors[ImGuiCol_HeaderHovered] = {0.34F, 0.23F, 0.60F, 0.95F};
  colors[ImGuiCol_HeaderActive] = {0.38F, 0.27F, 0.66F, 1.0F};
  colors[ImGuiCol_Button] = {0.18F, 0.15F, 0.30F, 1.0F};
  colors[ImGuiCol_ButtonHovered] = {0.30F, 0.22F, 0.50F, 1.0F};
  colors[ImGuiCol_ButtonActive] = {0.37F, 0.27F, 0.60F, 1.0F};
  colors[ImGuiCol_FrameBg] = {0.10F, 0.115F, 0.15F, 1.0F};
  colors[ImGuiCol_FrameBgHovered] = {0.16F, 0.17F, 0.24F, 1.0F};
  colors[ImGuiCol_CheckMark] = {0.70F, 0.58F, 1.0F, 1.0F};
}


glm::vec3 axisVector(int index) {
  if (index == 0) return {1.0F, 0.0F, 0.0F};
  if (index == 1) return {0.0F, 1.0F, 0.0F};
  return {0.0F, 0.0F, 1.0F};
}

glm::vec3 worldDeltaToParentLocal(const Scene& scene, const Entity& entity,
                                  const glm::vec3& worldDelta) {
  if (entity.parentId == 0) return worldDelta;
  const glm::mat3 parentBasis(scene.worldMatrix(entity.parentId));
  const float determinant = glm::determinant(parentBasis);
  if (std::abs(determinant) < 0.000001F) return worldDelta;
  return glm::inverse(parentBasis) * worldDelta;
}

void preserveGeometryPivot(Scene& scene, Entity& entity,
                           const glm::vec3& localPivot,
                           const glm::vec3& desiredWorldPivot) {
  const glm::vec3 currentWorldPivot =
    glm::vec3(scene.worldMatrix(entity.id) * glm::vec4(localPivot, 1.0F));
  const glm::vec3 correction = desiredWorldPivot - currentWorldPivot;
  if (glm::dot(correction, correction) > 1.0e-10F) {
    entity.transform.position += worldDeltaToParentLocal(scene, entity, correction);
  }
}

ImU32 axisColor(int index, bool highlighted) {
  if (highlighted) return IM_COL32(255, 235, 130, 255);
  if (index == 0) return IM_COL32(240, 75, 70, 255);
  if (index == 1) return IM_COL32(90, 220, 115, 255);
  return IM_COL32(85, 145, 255, 255);
}

bool projectToScreen(const glm::mat4& viewProjection,
                     const glm::vec3& worldPosition,
                     const ImVec2& viewportPosition,
                     const ImVec2& viewportSize,
                     ImVec2& screenPosition) {
  const glm::vec4 clip = viewProjection * glm::vec4(worldPosition, 1.0F);
  if (!std::isfinite(clip.w) || clip.w <= 0.0001F) return false;

  const glm::vec3 ndc = glm::vec3(clip) / clip.w;
  if (!std::isfinite(ndc.x) || !std::isfinite(ndc.y) || !std::isfinite(ndc.z) ||
      ndc.z < 0.0F || ndc.z > 1.0F) return false;

  screenPosition.x = viewportPosition.x + (ndc.x * 0.5F + 0.5F) * viewportSize.x;
  screenPosition.y = viewportPosition.y + (ndc.y * 0.5F + 0.5F) * viewportSize.y;
  return true;
}

// Clip selection lines against Vulkan's homogeneous clip volume before dividing by w.
// This keeps the yellow bounds stable when the camera approaches or crosses the near plane.
bool projectClippedSegment(const glm::mat4& viewProjection,
                           const glm::vec3& worldA, const glm::vec3& worldB,
                           const ImVec2& viewportPosition, const ImVec2& viewportSize,
                           ImVec2& screenA, ImVec2& screenB) {
  const glm::vec4 a = viewProjection * glm::vec4(worldA, 1.0F);
  const glm::vec4 b = viewProjection * glm::vec4(worldB, 1.0F);
  if (!std::isfinite(a.w) || !std::isfinite(b.w)) return false;
  const auto planeDistance = [](const glm::vec4& p, int plane) {
    switch (plane) {
      case 0: return p.w + p.x;
      case 1: return p.w - p.x;
      case 2: return p.w + p.y;
      case 3: return p.w - p.y;
      case 4: return p.z;
      case 5: return p.w - p.z;
      default: return p.w - 0.0001F;
    }
  };
  float tEnter = 0.0F;
  float tExit = 1.0F;
  for (int plane = 0; plane < 7; ++plane) {
    const float da = planeDistance(a, plane);
    const float db = planeDistance(b, plane);
    if (!std::isfinite(da) || !std::isfinite(db) || (da < 0.0F && db < 0.0F)) return false;
    if (da < 0.0F || db < 0.0F) {
      const float denominator = da - db;
      if (std::abs(denominator) < 1.0e-8F) return false;
      const float t = std::clamp(da / denominator, 0.0F, 1.0F);
      if (da < 0.0F) tEnter = std::max(tEnter, t);
      else tExit = std::min(tExit, t);
      if (tEnter > tExit) return false;
    }
  }
  const glm::vec4 clippedA = glm::mix(a, b, tEnter);
  const glm::vec4 clippedB = glm::mix(a, b, tExit);
  if (clippedA.w <= 0.0001F || clippedB.w <= 0.0001F) return false;
  const glm::vec3 ndcA = glm::vec3(clippedA) / clippedA.w;
  const glm::vec3 ndcB = glm::vec3(clippedB) / clippedB.w;
  if (!std::isfinite(ndcA.x) || !std::isfinite(ndcA.y) ||
      !std::isfinite(ndcB.x) || !std::isfinite(ndcB.y)) return false;
  screenA = {viewportPosition.x + (ndcA.x * 0.5F + 0.5F) * viewportSize.x,
             viewportPosition.y + (ndcA.y * 0.5F + 0.5F) * viewportSize.y};
  screenB = {viewportPosition.x + (ndcB.x * 0.5F + 0.5F) * viewportSize.x,
             viewportPosition.y + (ndcB.y * 0.5F + 0.5F) * viewportSize.y};
  return true;
}

float distanceToSegment(const ImVec2& point, const ImVec2& a, const ImVec2& b,
                        float* outT = nullptr) {
  const ImVec2 ab{b.x - a.x, b.y - a.y};
  const ImVec2 ap{point.x - a.x, point.y - a.y};
  const float lengthSquared = ab.x * ab.x + ab.y * ab.y;
  const float t = lengthSquared > 0.0001F
    ? std::clamp((ap.x * ab.x + ap.y * ab.y) / lengthSquared, 0.0F, 1.0F)
    : 0.0F;
  if (outT) *outT = t;
  const ImVec2 closest{a.x + ab.x * t, a.y + ab.y * t};
  const float dx = point.x - closest.x;
  const float dy = point.y - closest.y;
  return std::sqrt(dx * dx + dy * dy);
}

bool buildMouseRay(const Camera& camera, float aspect,
                   const ImVec2& mouse, const ImVec2& viewportPosition,
                   const ImVec2& viewportSize,
                   glm::vec3& rayOrigin, glm::vec3& rayDirection) {
  if (viewportSize.x <= 1.0F || viewportSize.y <= 1.0F) return false;

  const float localX = (mouse.x - viewportPosition.x) / viewportSize.x;
  const float localY = (mouse.y - viewportPosition.y) / viewportSize.y;
  const float ndcX = localX * 2.0F - 1.0F;
  const float ndcY = localY * 2.0F - 1.0F;

  const glm::mat4 inverseViewProjection = glm::inverse(camera.viewProjection(aspect));
  glm::vec4 nearPoint = inverseViewProjection * glm::vec4(ndcX, ndcY, 0.0F, 1.0F);
  glm::vec4 farPoint = inverseViewProjection * glm::vec4(ndcX, ndcY, 1.0F, 1.0F);
  if (std::abs(nearPoint.w) < 0.000001F || std::abs(farPoint.w) < 0.000001F) return false;

  nearPoint /= nearPoint.w;
  farPoint /= farPoint.w;
  rayOrigin = glm::vec3(nearPoint);
  rayDirection = glm::normalize(glm::vec3(farPoint - nearPoint));
  return std::isfinite(rayDirection.x) && std::isfinite(rayDirection.y) &&
         std::isfinite(rayDirection.z);
}

bool intersectAabb(const glm::vec3& origin, const glm::vec3& direction,
                  const glm::vec3& boundsMin, const glm::vec3& boundsMax,
                  float& hitDistance) {
  float tMin = 0.0F;
  float tMax = std::numeric_limits<float>::max();
  for (int axis = 0; axis < 3; ++axis) {
    const float o = origin[axis];
    const float d = direction[axis];
    if (std::abs(d) < 0.000001F) {
      if (o < boundsMin[axis] || o > boundsMax[axis]) return false;
      continue;
    }
    float t1 = (boundsMin[axis] - o) / d;
    float t2 = (boundsMax[axis] - o) / d;
    if (t1 > t2) std::swap(t1, t2);
    tMin = std::max(tMin, t1);
    tMax = std::min(tMax, t2);
    if (tMin > tMax) return false;
  }
  hitDistance = tMin;
  return tMax >= 0.0F;
}

bool intersectTriangle(const glm::vec3& origin, const glm::vec3& direction,
                       const glm::vec3& a, const glm::vec3& b, const glm::vec3& c,
                       float& hitDistance) {
  const glm::vec3 edge1 = b - a;
  const glm::vec3 edge2 = c - a;
  const glm::vec3 p = glm::cross(direction, edge2);
  const float determinant = glm::dot(edge1, p);
  if (std::abs(determinant) < 0.000001F) return false;
  const float inverseDeterminant = 1.0F / determinant;
  const glm::vec3 t = origin - a;
  const float u = glm::dot(t, p) * inverseDeterminant;
  if (u < 0.0F || u > 1.0F) return false;
  const glm::vec3 q = glm::cross(t, edge1);
  const float v = glm::dot(direction, q) * inverseDeterminant;
  if (v < 0.0F || u + v > 1.0F) return false;
  const float distance = glm::dot(edge2, q) * inverseDeterminant;
  if (distance < 0.0F) return false;
  hitDistance = distance;
  return true;
}

std::uint64_t pickEntity(const Scene& scene, const Camera& camera, float aspect,
                         const ImVec2& mouse, const ImVec2& viewportPosition,
                         const ImVec2& viewportSize) {
  glm::vec3 rayOrigin{0.0F};
  glm::vec3 rayDirection{0.0F};
  if (!buildMouseRay(camera, aspect, mouse, viewportPosition, viewportSize,
                     rayOrigin, rayDirection)) return 0;

  float nearest = std::numeric_limits<float>::max();
  std::uint64_t pickedId = 0;

  for (const auto& entity : scene.entities()) {
    if (!entity.visible || !entity.meshRenderer) continue;
    if (std::abs(entity.transform.scale.x) < 0.000001F ||
        std::abs(entity.transform.scale.y) < 0.000001F ||
        std::abs(entity.transform.scale.z) < 0.000001F) continue;

    const glm::mat4 inverseModel = glm::inverse(scene.worldMatrix(entity.id));
    const glm::vec3 localOrigin = glm::vec3(inverseModel * glm::vec4(rayOrigin, 1.0F));
    const glm::vec3 localDirection = glm::vec3(inverseModel * glm::vec4(rayDirection, 0.0F));
    const glm::vec3 boundsMin = entity.meshRenderer && entity.meshRenderer->geometry ? entity.meshRenderer->geometry->boundsMin : glm::vec3(-1.0F);
    const glm::vec3 boundsMax = entity.meshRenderer && entity.meshRenderer->geometry ? entity.meshRenderer->geometry->boundsMax : glm::vec3(1.0F);

    float boundsHit = 0.0F;
    if (!intersectAabb(localOrigin, localDirection, boundsMin, boundsMax, boundsHit) ||
        boundsHit >= nearest) continue;

    float objectHit = std::numeric_limits<float>::max();
    if (entity.meshRenderer && entity.meshRenderer->geometry) {
      const auto& geometry = *entity.meshRenderer->geometry;
      for (std::size_t index = 0; index + 2 < geometry.indices.size(); index += 3) {
        const auto ia = geometry.indices[index];
        const auto ib = geometry.indices[index + 1];
        const auto ic = geometry.indices[index + 2];
        if (ia >= geometry.vertices.size() || ib >= geometry.vertices.size() ||
            ic >= geometry.vertices.size()) continue;
        float triangleHit = 0.0F;
        if (intersectTriangle(localOrigin, localDirection,
                              geometry.vertices[ia].position,
                              geometry.vertices[ib].position,
                              geometry.vertices[ic].position, triangleHit)) {
          objectHit = std::min(objectHit, triangleHit);
        }
      }
    } else {
      objectHit = boundsHit;
    }

    if (objectHit < nearest) {
      nearest = objectHit;
      pickedId = entity.id;
    }
  }
  return pickedId;
}

bool intersectMouseRayPlane(const Camera& camera, float aspect,
                            const ImVec2& mouse, const ImVec2& viewportPosition,
                            const ImVec2& viewportSize, const glm::vec3& planePoint,
                            const glm::vec3& planeNormal, glm::vec3& hitPoint) {
  glm::vec3 origin{0.0F};
  glm::vec3 direction{0.0F};
  if (!buildMouseRay(camera, aspect, mouse, viewportPosition, viewportSize, origin, direction)) {
    return false;
  }
  const float denominator = glm::dot(direction, planeNormal);
  if (std::abs(denominator) < 0.00001F) return false;
  const float distance = glm::dot(planePoint - origin, planeNormal) / denominator;
  if (distance < 0.0F) return false;
  hitPoint = origin + direction * distance;
  return true;
}

bool pointInQuad(const ImVec2& point, const std::array<ImVec2, 4>& quad) {
  float previousSign = 0.0F;
  for (std::size_t index = 0; index < quad.size(); ++index) {
    const ImVec2& a = quad[index];
    const ImVec2& b = quad[(index + 1) % quad.size()];
    const float cross = (b.x - a.x) * (point.y - a.y) -
                        (b.y - a.y) * (point.x - a.x);
    if (std::abs(cross) < 0.001F) continue;
    if (previousSign == 0.0F) previousSign = cross;
    else if ((previousSign < 0.0F) != (cross < 0.0F)) return false;
  }
  return true;
}

std::optional<std::filesystem::path> chooseModelFile() {
  std::array<wchar_t, 32768> filename{};
  const wchar_t filter[] =
    L"RAGE supported 3D models (*.gltf;*.glb;*.fbx;*.usd;*.usda;*.usdc;*.usdz;*.obj;*.dae;*.wrl;*.vrml;*.x3d;*.x3dv;*.3ds;*.stl;*.ply;*.3mf)\0"
    L"*.gltf;*.glb;*.fbx;*.usd;*.usda;*.usdc;*.usdz;*.obj;*.dae;*.wrl;*.vrml;*.x3d;*.x3dv;*.3ds;*.stl;*.ply;*.3mf\0"
    L"All files (*.*)\0*.*\0\0";
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.lpstrFilter = filter;
  dialog.lpstrFile = filename.data();
  dialog.nMaxFile = static_cast<DWORD>(filename.size());
  dialog.lpstrTitle = L"Import a 3D model or scene into RAGE";
  dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&dialog)) return std::nullopt;
  return std::filesystem::path(filename.data());
}

std::optional<std::filesystem::path> chooseEnvironmentHdrFile() {
  std::array<wchar_t, 32768> filename{};
  const wchar_t filter[] =
    L"Radiance HDR (*.hdr;*.rgbe)\0*.hdr;*.rgbe\0All files (*.*)\0*.*\0\0";
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.lpstrFilter = filter;
  dialog.lpstrFile = filename.data();
  dialog.nMaxFile = static_cast<DWORD>(filename.size());
  dialog.lpstrTitle = L"Choose an HDR environment for RAGE IBL";
  dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&dialog)) return std::nullopt;
  return std::filesystem::path(filename.data());
}

std::optional<std::filesystem::path> chooseProjectManifestFile() {
  std::array<wchar_t, 32768> filename{};
  const wchar_t filter[] = L"RAGE Project (RAGEProject.json)\0RAGEProject.json\0JSON files (*.json)\0*.json\0\0";
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.lpstrFilter = filter;
  dialog.lpstrFile = filename.data();
  dialog.nMaxFile = static_cast<DWORD>(filename.size());
  dialog.lpstrTitle = L"Open a RAGE project";
  dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&dialog)) return std::nullopt;
  return std::filesystem::path(filename.data());
}

std::optional<std::filesystem::path> chooseProjectParentFolder() {
  BROWSEINFOW info{};
  info.lpszTitle = L"Choose where RAGE should create the project";
  info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
  PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&info);
  if (!selected) return std::nullopt;
  std::array<wchar_t, MAX_PATH> folder{};
  const bool ok = SHGetPathFromIDListW(selected, folder.data()) == TRUE;
  CoTaskMemFree(selected);
  if (!ok) return std::nullopt;
  return std::filesystem::path(folder.data());
}

std::optional<std::filesystem::path> chooseAssetDependencyRootFolder() {
  BROWSEINFOW info{};
  info.lpszTitle = L"Choose the folder containing the model and its dependencies";
  info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
  PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&info);
  if (!selected) return std::nullopt;
  std::array<wchar_t, MAX_PATH> folder{};
  const bool ok = SHGetPathFromIDListW(selected, folder.data()) == TRUE;
  CoTaskMemFree(selected);
  if (!ok) return std::nullopt;
  return std::filesystem::path(folder.data());
}

const char* dependencyKindLabel(AssetDependencyKind kind) {
  switch (kind) {
    case AssetDependencyKind::Model: return "MODEL";
    case AssetDependencyKind::Buffer: return "BUFFER";
    case AssetDependencyKind::MaterialLibrary: return "MATERIAL";
    case AssetDependencyKind::Texture: return "TEXTURE";
    case AssetDependencyKind::ExternalResource: return "RESOURCE";
  }
  return "UNKNOWN";
}

std::optional<std::filesystem::path> chooseWaveFile() {
  std::array<wchar_t, 32768> filename{};
  const wchar_t filter[] = L"WAV audio (*.wav)\0*.wav\0All files (*.*)\0*.*\0\0";
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.lpstrFilter = filter;
  dialog.lpstrFile = filename.data();
  dialog.nMaxFile = static_cast<DWORD>(filename.size());
  dialog.lpstrTitle = L"Import a WAV audio asset";
  dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&dialog)) return std::nullopt;
  return std::filesystem::path(filename.data());
}

std::optional<std::filesystem::path> chooseLuaFile() {
  std::array<wchar_t, 32768> filename{};
  const wchar_t filter[] = L"Lua scripts (*.lua)\0*.lua\0All files (*.*)\0*.*\0\0";
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.lpstrFilter = filter;
  dialog.lpstrFile = filename.data();
  dialog.nMaxFile = static_cast<DWORD>(filename.size());
  dialog.lpstrTitle = L"Assign a Lua script to this entity";
  dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&dialog)) return std::nullopt;
  return std::filesystem::path(filename.data());
}

std::string safeScriptStem(std::string name) {
  for (char& value : name) {
    const unsigned char ch = static_cast<unsigned char>(value);
    if (!(std::isalnum(ch) || value == '_' || value == '-')) value = '_';
  }
  if (name.empty()) name = "Entity";
  return name;
}

struct GizmoAxisVisual {
  glm::vec3 worldAxis{0.0F};
  ImVec2 end{0.0F, 0.0F};
  glm::vec2 screenDirection{0.0F};
  float pixelLength{0.0F};
};

} // namespace

bool EditorLayer::initialize() {
  if (initialized_) return true;
  setTheme();
  ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  const char* profile = std::getenv("USERPROFILE");
  const std::filesystem::path defaultRoot = profile && *profile
    ? std::filesystem::path(profile) / "Documents" / "RAGE Projects"
    : std::filesystem::current_path() / "RAGE Projects";
  const std::string defaultPath = defaultRoot.string();
  std::copy_n(defaultPath.c_str(), std::min(defaultPath.size(), newProjectLocation_.size() - 1U),
              newProjectLocation_.data());
  const char defaultName[] = "MyFirstGame";
  std::copy_n(defaultName, sizeof(defaultName), newProjectName_.data());
  loadRecentProjects();
  projectManagerOpen_ = true;
  projectLoaded_ = false;
  initialized_ = true;
  return true;
}

void EditorLayer::render(Scene& scene, const Camera& camera, AudioSystem& audio, ScriptSystem& scripts) {
  if (!initialized_) return;
  assetProjectManager_.tick();
  ImGui::GetIO().FontGlobalScale = uiScale_;
  const ImGuiIO& io = ImGui::GetIO();
  const ImVec2 display = io.DisplaySize;
  if (projectManagerOpen_ || !projectLoaded_) {
    viewportRect_ = glm::vec4(0.0F);
    viewportHovered_ = false;
    viewportAspect_ = display.x / std::max(display.y, 1.0F);
    renderProjectManager(scene);
    ImGui::Render();
    return;
  }

  if (!playModeSession_.isPlaying() && !io.WantCaptureKeyboard &&
      !io.WantTextInput && io.KeyCtrl) {
    if (ImGui::IsKeyPressed(ImGuiKey_S, false)) {
      saveScene(scene);
      saveProjectSettings();
      saveUiCanvas();
    }
    const bool undoPressed = ImGui::IsKeyPressed(ImGuiKey_Z, false) && !io.KeyShift;
    const bool redoPressed = ImGui::IsKeyPressed(ImGuiKey_Y, false) ||
                             (ImGui::IsKeyPressed(ImGuiKey_Z, false) && io.KeyShift);
    if (undoPressed && !undoHistory_.empty()) {
      EditorCommand command = std::move(undoHistory_.back());
      undoHistory_.pop_back();
      applySceneSnapshot(scene, command.before);
      redoHistory_.push_back(std::move(command));
    } else if (redoPressed && !redoHistory_.empty()) {
      EditorCommand command = std::move(redoHistory_.back());
      redoHistory_.pop_back();
      applySceneSnapshot(scene, command.after);
      undoHistory_.push_back(std::move(command));
    }
  }

  if (display.x < 640.0F || display.y < 420.0F) {
    viewportRect_ = glm::vec4(0.0F);
    viewportHovered_ = false;
    viewportAspect_ = display.x / std::max(display.y, 1.0F);
    ImGui::SetNextWindowPos({0.0F, 0.0F});
    ImGui::SetNextWindowSize(display);
    ImGui::Begin("RAGE Editor", nullptr, ImGuiWindowFlags_NoDecoration);
    ImGui::TextUnformatted("RAGE Engine Editor");
    ImGui::TextUnformatted("Increase window size to show panels.");
    ImGui::End();
    ImGui::Render();
    return;
  }

  ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);
  const float top = 44.0F;
  const float bottom = std::clamp(display.y * 0.25F, 170.0F, 245.0F);
  const float left = std::clamp(display.x * 0.18F, 220.0F, 285.0F);
  const float right = std::clamp(display.x * 0.22F, 285.0F, 350.0F);
  const float viewportWidth = std::max(120.0F, display.x - left - right);
  const float viewportHeight = std::max(120.0F, display.y - top - bottom);
  viewportAspect_ = viewportWidth / viewportHeight;
  viewportHovered_ = false;

  if (!selectionInitialized_) {
    selectedEntity_ = scene.entities().empty() ? 0 : scene.entities().front().id;
    selectionInitialized_ = true;
  }

  renderToolbar(scene, audio);
  renderHierarchy(scene, audio, scripts, left, viewportHeight);
  renderInspector(scene, right, viewportHeight, display.x - right);
  renderViewport(scene, camera, left, top, viewportWidth, viewportHeight);
  renderContentBrowser(scene, left, display.y - bottom, viewportWidth, bottom);
  if (uiDesignerVisible_) renderUiDesigner();
  if (scriptEditorVisible_) renderScriptEditor(scene, scripts);
  if (scriptConsoleVisible_) renderScriptConsole(scripts);
  ImGui::Render();
}

void EditorLayer::beginPlayMode(Scene& scene) {
  if (playModeSession_.isPlaying()) return;

  // Scene data is owned by PlayModeSession; capture editor-owned project data
  // separately so UI and render-setting tweaks are temporary as well.
  EditorPlaySnapshot editorSnapshot;
  editorSnapshot.uiCanvas = uiCanvas_;
  editorSnapshot.selectedUiElement = selectedUiElement_;
  editorSnapshot.uiScale = uiScale_;
  editorSnapshot.audioPreviewVolume = audioPreviewVolume_;
  editorSnapshot.exposureEv = exposureEv_;
  editorSnapshot.shadowSettings = shadowSettings_;
  editorSnapshot.screenSpaceSettings = screenSpaceSettings_;
  editorSnapshot.cloudSettings = cloudSettings_;

  if (!playModeSession_.begin(scene)) return;
  editorPlaySnapshot_ = std::move(editorSnapshot);

  gizmoDragging_ = false;
  gizmoDragAxis_ = GizmoAxis::None;
  gizmoDragPlane_ = GizmoPlane::None;
  gizmoStartEntityId_ = 0;
  inspectorEditActive_ = false;
  uiDesignerDragging_ = false;
  uiPreviewInteraction_ = false;
  statusMessage_ = "Play Mode started. Runtime changes will be discarded when stopped.";
}

void EditorLayer::stopPlayMode(Scene& scene, AudioSystem* audio) {
  if (!playModeSession_.stop(scene)) return;

  if (editorPlaySnapshot_) {
    uiCanvas_ = std::move(editorPlaySnapshot_->uiCanvas);
    selectedUiElement_ = editorPlaySnapshot_->selectedUiElement;
    uiScale_ = editorPlaySnapshot_->uiScale;
    audioPreviewVolume_ = editorPlaySnapshot_->audioPreviewVolume;
    exposureEv_ = editorPlaySnapshot_->exposureEv;
    shadowSettings_ = editorPlaySnapshot_->shadowSettings;
    screenSpaceSettings_ = editorPlaySnapshot_->screenSpaceSettings;
    cloudSettings_ = editorPlaySnapshot_->cloudSettings;
    editorPlaySnapshot_.reset();
  }
  std::string audioRestoreError;
  const bool audioVolumeRestored =
    !audio || audio->setVolume(audioPreviewVolume_, &audioRestoreError);
  if (!scene.findEntity(selectedEntity_)) {
    selectedEntity_ = scene.entities().empty() ? 0 : scene.entities().front().id;
  }
  if (selectedUiElement_ != 0 && !uiCanvas_.find(selectedUiElement_)) {
    selectedUiElement_ = 0;
  }
  selectionInitialized_ = true;
  gizmoDragging_ = false;
  gizmoDragAxis_ = GizmoAxis::None;
  gizmoDragPlane_ = GizmoPlane::None;
  gizmoStartEntityId_ = 0;
  inspectorEditActive_ = false;
  uiDesignerDragging_ = false;
  uiPreviewInteraction_ = false;
  statusMessage_ = "Play Mode stopped. The original edit scene and editor settings have been restored.";
  if (!audioVolumeRestored && !audioRestoreError.empty()) {
    statusMessage_ += " Audio preview volume restore failed: " + audioRestoreError;
  }
}

std::filesystem::path EditorLayer::recentProjectsFile() const {
  const char* appData = std::getenv("APPDATA");
  const std::filesystem::path root = appData && *appData
    ? std::filesystem::path(appData) / "RAGE"
    : std::filesystem::current_path() / ".rage";
  return root / "recent_projects.txt";
}

void EditorLayer::loadRecentProjects() {
  recentProjects_.clear();
  try {
    const auto file = recentProjectsFile();
    if (!std::filesystem::exists(file)) return;
    std::ifstream input(file, std::ios::binary);
    std::string line;
    while (std::getline(input, line)) {
      if (line.empty()) continue;
      const std::filesystem::path manifest(line);
      if (std::filesystem::is_regular_file(manifest) &&
          std::find(recentProjects_.begin(), recentProjects_.end(), manifest) == recentProjects_.end()) {
        recentProjects_.push_back(manifest);
      }
      if (recentProjects_.size() >= 12U) break;
    }
  } catch (const std::filesystem::filesystem_error&) {
    projectManagerStatus_ = "Some recent project paths could not be read.";
  }
}

void EditorLayer::saveRecentProjects() const {
  try {
    const auto file = recentProjectsFile();
    std::filesystem::create_directories(file.parent_path());
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    for (const auto& path : recentProjects_) output << path.string() << '\n';
  } catch (const std::filesystem::filesystem_error&) {
    // Recent-project persistence is best-effort and must not prevent project opening.
  }
}

void EditorLayer::addRecentProject(const std::filesystem::path& manifestPath) {
  std::error_code error;
  const auto canonical = std::filesystem::weakly_canonical(manifestPath, error);
  const auto normalized = error ? std::filesystem::absolute(manifestPath) : canonical;
  recentProjects_.erase(std::remove(recentProjects_.begin(), recentProjects_.end(), normalized),
                        recentProjects_.end());
  recentProjects_.insert(recentProjects_.begin(), normalized);
  if (recentProjects_.size() > 10U) recentProjects_.resize(10U);
  saveRecentProjects();
}

bool EditorLayer::createNewProject(Scene& scene) {
  const std::string projectName(newProjectName_.data());
  const std::string location(newProjectLocation_.data());
  if (projectName.empty() || location.empty()) {
    projectManagerStatus_ = "Enter a project name and a destination folder.";
    return false;
  }
  if (projectName.find_first_of("<>:\"/\\|?*") != std::string::npos ||
      projectName == "." || projectName == "..") {
    projectManagerStatus_ = "Project name contains characters that Windows does not allow in folder names.";
    return false;
  }

  try {
    const auto root = std::filesystem::absolute(std::filesystem::path(location) / projectName);
    if (std::filesystem::exists(root) && !std::filesystem::is_empty(root)) {
      projectManagerStatus_ = "The destination already exists and is not empty. Choose another name or folder.";
      return false;
    }
    for (const auto* folder : {
      "Assets/Scenes", "Assets/Models", "Assets/Meshes", "Assets/Materials",
      "Assets/Textures", "Assets/Shaders", "Assets/Audio", "Assets/Effects",
      "Assets/Atmosphere", "Assets/Scripts", "Assets/UI", "Assets/Presets",
      "Assets/Environment", "Config", "Builds", "Cache"
    }) std::filesystem::create_directories(root / folder);

    const auto manifest = root / "RAGEProject.json";
    nlohmann::json project{
      {"schemaVersion", 1},
      {"name", projectName},
      {"engineVersion", "0.23.0"},
      {"startupScene", "Assets/Scenes/Main.ragescene"}
    };
    {
      std::ofstream output(manifest, std::ios::binary | std::ios::trunc);
      output << project.dump(2);
      if (!output) throw std::runtime_error("Could not write RAGEProject.json.");
    }

    scene.restore(SceneSnapshot{});
    auto& cube = scene.createEntity("Cube", EntityKind::Mesh);
    cube.meshRenderer->geometry = createPrimitiveGeometry(PrimitiveType::Cube);
    cube.meshRenderer->assetPath = "builtin://Cube";
    const std::uint64_t startupCubeId = cube.id;
    auto& light = scene.createEntity("Directional Light", EntityKind::DirectionalLight);
    light.directionalLight->direction = {-0.4F, -1.0F, -0.3F};
    auto& pointLight = scene.createEntity("Point Light", EntityKind::Empty);
    pointLight.transform.position = {2.5F, 3.0F, 2.5F};
    pointLight.pointLight.emplace();
    const auto sceneFile = root / "Assets/Scenes/Main.ragescene";
    std::string sceneError;
    if (!scene.save(sceneFile, &sceneError)) {
      projectManagerStatus_ = "Project folder was created, but its startup scene could not be saved: " + sceneError;
      return false;
    }
    activeProjectPath_ = root;
    scenePath_ = sceneFile.string();
    uiCanvas_ = UiCanvas{};
    uiDesignerVisible_ = false;
    projectLoaded_ = true;
    projectManagerOpen_ = false;
    selectedEntity_ = startupCubeId;
    selectionInitialized_ = true;
    undoHistory_.clear();
    redoHistory_.clear();
    shadowSettings_ = render::ShadowSettings{};
    screenSpaceSettings_ = render::ScreenSpaceSettings{};
    exposureEv_ = 0.0F;
    uiScale_ = 1.0F;
    audioPreviewVolume_ = 0.8F;
    audioPreviewPath_.clear();
    audioLooping_ = false;
    saveProjectSettings();
    saveUiCanvas();
    addRecentProject(manifest);
    std::string assetManagerError;
    if (!assetProjectManager_.openProject(root, &assetManagerError)) {
      statusMessage_ = "Project created, but asset management could not start: " + assetManagerError;
    } else {
      statusMessage_ = "Created project " + projectName;
    }
    projectManagerStatus_.clear();
    return true;
  } catch (const std::exception& exception) {
    projectManagerStatus_ = "Project creation failed: " + std::string(exception.what());
    return false;
  }
}

bool EditorLayer::openProject(Scene& scene, const std::filesystem::path& manifestPath) {
  try {
    if (!std::filesystem::is_regular_file(manifestPath)) {
      projectManagerStatus_ = "Selected file is not a RAGE project manifest.";
      return false;
    }
    std::ifstream input(manifestPath, std::ios::binary);
    nlohmann::json project;
    input >> project;
    if (!project.is_object() || !project.contains("startupScene")) {
      projectManagerStatus_ = "This project manifest is invalid or belongs to an unsupported format.";
      return false;
    }
    const auto root = std::filesystem::absolute(manifestPath.parent_path());
    const std::string startupScene = project.value("startupScene", std::string("Assets/Scenes/Main.ragescene"));
    const auto sceneFile = root / std::filesystem::path(startupScene);
    std::filesystem::create_directories(sceneFile.parent_path());
    scene.restore(SceneSnapshot{});
    if (std::filesystem::exists(sceneFile)) {
      std::string sceneError;
      if (!scene.load(sceneFile, &sceneError)) {
        projectManagerStatus_ = "Could not load the startup scene: " + sceneError;
        return false;
      }
    } else {
      auto& cube = scene.createEntity("Cube", EntityKind::Mesh);
      cube.meshRenderer->geometry = createPrimitiveGeometry(PrimitiveType::Cube);
      cube.meshRenderer->assetPath = "builtin://Cube";
      scene.createEntity("Directional Light", EntityKind::DirectionalLight);
      auto& pointLight = scene.createEntity("Point Light", EntityKind::Empty);
      pointLight.transform.position = {2.5F, 3.0F, 2.5F};
      pointLight.pointLight.emplace();
      std::string sceneError;
      if (!scene.save(sceneFile, &sceneError)) {
        projectManagerStatus_ = "Startup scene is missing and could not be created: " + sceneError;
        return false;
      }
    }
    activeProjectPath_ = root;
    scenePath_ = sceneFile.string();
    loadUiCanvas();
    uiDesignerVisible_ = false;
    projectLoaded_ = true;
    projectManagerOpen_ = false;
    selectedEntity_ = scene.entities().empty() ? 0 : scene.entities().front().id;
    selectionInitialized_ = true;
    undoHistory_.clear();
    redoHistory_.clear();
    shadowSettings_ = render::ShadowSettings{};
    screenSpaceSettings_ = render::ScreenSpaceSettings{};
    exposureEv_ = 0.0F;
    uiScale_ = 1.0F;
    audioPreviewVolume_ = 0.8F;
    audioPreviewPath_.clear();
    audioLooping_ = false;
    loadProjectSettings();
    addRecentProject(manifestPath);
    std::string assetManagerError;
    if (!assetProjectManager_.openProject(root, &assetManagerError)) {
      statusMessage_ = "Project opened, but asset management could not start: " + assetManagerError;
    } else {
      statusMessage_ = "Opened project " + project.value("name", root.filename().string());
    }
    projectManagerStatus_.clear();
    return true;
  } catch (const std::exception& exception) {
    projectManagerStatus_ = "Could not open project: " + std::string(exception.what());
    return false;
  }
}

void EditorLayer::saveProjectSettings() {
  if (playModeSession_.isPlaying()) {
    statusMessage_ = "Stop Play Mode before saving project settings.";
    return;
  }
  if (!projectLoaded_ || activeProjectPath_.empty()) return;
  try {
    nlohmann::json settings{
      {"version", 1},
      {"exposureEv", exposureEv_},
      {"uiScale", uiScale_},
      {"audioPreviewVolume", audioPreviewVolume_},
      {"shadows", {
        {"maxDistance", shadowSettings_.maxDistance},
        {"splitLambda", shadowSettings_.splitLambda},
        {"cascadeBlend", shadowSettings_.cascadeBlend},
        {"depthBias", shadowSettings_.depthBias},
        {"normalBias", shadowSettings_.normalBias},
        {"qualityPreset", static_cast<std::uint32_t>(shadowSettings_.qualityPreset)},
        {"filter", static_cast<std::uint32_t>(shadowSettings_.filter)},
        {"customResolution", shadowSettings_.customResolution},
        {"pcfRadius", shadowSettings_.pcfRadius},
        {"pcssLightSize", shadowSettings_.pcssLightSize},
        {"pcssBlockerSamples", shadowSettings_.pcssBlockerSamples},
        {"pcssFilterSamples", shadowSettings_.pcssFilterSamples},
        {"debugCascadeColors", shadowSettings_.debugCascadeColors}
      }},
      {"screenSpace", {
        {"reflectionsEnabled", screenSpaceSettings_.reflectionsEnabled},
        {"indirectLightingEnabled", screenSpaceSettings_.indirectLightingEnabled},
        {"reflectionMaxDistance", screenSpaceSettings_.reflectionMaxDistance},
        {"reflectionThickness", screenSpaceSettings_.reflectionThickness},
        {"indirectRadiusPixels", screenSpaceSettings_.indirectRadiusPixels},
        {"reflectionStrength", screenSpaceSettings_.reflectionStrength},
        {"indirectStrength", screenSpaceSettings_.indirectStrength},
        {"indirectHistoryWeight", screenSpaceSettings_.indirectHistoryWeight}
      }},
      {"clouds", {
        {"enabled", cloudSettings_.enabled},
        {"quality", static_cast<std::uint32_t>(cloudSettings_.quality)},
        {"coverage", cloudSettings_.coverage},
        {"density", cloudSettings_.density},
        {"baseAltitude", cloudSettings_.baseAltitude},
        {"thickness", cloudSettings_.thickness},
        {"windSpeed", cloudSettings_.windSpeed},
        {"windDirection", {cloudSettings_.windDirection.x, cloudSettings_.windDirection.y}},
        {"detailScale", cloudSettings_.detailScale},
        {"silverLining", cloudSettings_.silverLining},
        {"ambientMultiplier", cloudSettings_.ambientMultiplier}
      }}
    };
    const auto file = activeProjectPath_ / "Config" / "EditorSettings.json";
    std::filesystem::create_directories(file.parent_path());
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output << settings.dump(2);
    if (!output) statusMessage_ = "Could not save project editor settings.";
    else statusMessage_ = "Project editor settings saved.";
  } catch (const std::exception& exception) {
    statusMessage_ = "Settings save failed: " + std::string(exception.what());
  }
}

void EditorLayer::loadProjectSettings() {
  if (activeProjectPath_.empty()) return;
  const auto file = activeProjectPath_ / "Config" / "EditorSettings.json";
  if (!std::filesystem::is_regular_file(file)) return;
  try {
    std::ifstream input(file, std::ios::binary);
    nlohmann::json settings;
    input >> settings;
    exposureEv_ = std::clamp(settings.value("exposureEv", 0.0F), -5.0F, 5.0F);
    uiScale_ = std::clamp(settings.value("uiScale", 1.0F), 0.75F, 1.5F);
    audioPreviewVolume_ = std::clamp(settings.value("audioPreviewVolume", 0.8F), 0.0F, 1.0F);
    const auto shadow = settings.value("shadows", nlohmann::json::object());
    shadowSettings_.maxDistance = shadow.value("maxDistance", shadowSettings_.maxDistance);
    shadowSettings_.splitLambda = shadow.value("splitLambda", shadowSettings_.splitLambda);
    shadowSettings_.cascadeBlend = shadow.value("cascadeBlend", shadowSettings_.cascadeBlend);
    shadowSettings_.depthBias = shadow.value("depthBias", shadowSettings_.depthBias);
    shadowSettings_.normalBias = shadow.value("normalBias", shadowSettings_.normalBias);
    shadowSettings_.qualityPreset = static_cast<render::ShadowQualityPreset>(
      shadow.value("qualityPreset", static_cast<std::uint32_t>(shadowSettings_.qualityPreset)));
    shadowSettings_.filter = static_cast<render::ShadowFilter>(
      shadow.value("filter", static_cast<std::uint32_t>(shadowSettings_.filter)));
    shadowSettings_.customResolution = shadow.value("customResolution", shadowSettings_.customResolution);
    shadowSettings_.pcfRadius = shadow.value("pcfRadius", shadowSettings_.pcfRadius);
    shadowSettings_.pcssLightSize = shadow.value("pcssLightSize", shadowSettings_.pcssLightSize);
    shadowSettings_.pcssBlockerSamples = shadow.value("pcssBlockerSamples", shadowSettings_.pcssBlockerSamples);
    shadowSettings_.pcssFilterSamples = shadow.value("pcssFilterSamples", shadowSettings_.pcssFilterSamples);
    shadowSettings_.debugCascadeColors = shadow.value("debugCascadeColors", shadowSettings_.debugCascadeColors);
    shadowSettings_ = render::sanitizeShadowSettings(shadowSettings_);
    const auto effects = settings.value("screenSpace", nlohmann::json::object());
    screenSpaceSettings_.reflectionsEnabled = effects.value("reflectionsEnabled", screenSpaceSettings_.reflectionsEnabled);
    screenSpaceSettings_.indirectLightingEnabled = effects.value("indirectLightingEnabled", screenSpaceSettings_.indirectLightingEnabled);
    screenSpaceSettings_.reflectionMaxDistance = effects.value("reflectionMaxDistance", screenSpaceSettings_.reflectionMaxDistance);
    screenSpaceSettings_.reflectionThickness = effects.value("reflectionThickness", screenSpaceSettings_.reflectionThickness);
    screenSpaceSettings_.indirectRadiusPixels = effects.value("indirectRadiusPixels", screenSpaceSettings_.indirectRadiusPixels);
    screenSpaceSettings_.reflectionStrength = effects.value("reflectionStrength", screenSpaceSettings_.reflectionStrength);
    screenSpaceSettings_.indirectStrength = effects.value("indirectStrength", screenSpaceSettings_.indirectStrength);
    screenSpaceSettings_.indirectHistoryWeight = effects.value("indirectHistoryWeight", screenSpaceSettings_.indirectHistoryWeight);
    screenSpaceSettings_ = render::sanitizeScreenSpaceSettings(screenSpaceSettings_);
    const auto clouds = settings.value("clouds", nlohmann::json::object());
    cloudSettings_.enabled = clouds.value("enabled", cloudSettings_.enabled);
    cloudSettings_.quality = static_cast<render::CloudQuality>(
      clouds.value("quality", static_cast<std::uint32_t>(cloudSettings_.quality)));
    cloudSettings_.coverage = clouds.value("coverage", cloudSettings_.coverage);
    cloudSettings_.density = clouds.value("density", cloudSettings_.density);
    cloudSettings_.baseAltitude = clouds.value("baseAltitude", cloudSettings_.baseAltitude);
    cloudSettings_.thickness = clouds.value("thickness", cloudSettings_.thickness);
    cloudSettings_.windSpeed = clouds.value("windSpeed", cloudSettings_.windSpeed);
    const auto wind = clouds.value("windDirection", nlohmann::json::array({0.72F, 0.38F}));
    if (wind.is_array() && wind.size() == 2) {
      cloudSettings_.windDirection = {wind[0].get<float>(), wind[1].get<float>()};
    }
    cloudSettings_.detailScale = clouds.value("detailScale", cloudSettings_.detailScale);
    cloudSettings_.silverLining = clouds.value("silverLining", cloudSettings_.silverLining);
    cloudSettings_.ambientMultiplier = clouds.value("ambientMultiplier", cloudSettings_.ambientMultiplier);
    cloudSettings_ = render::sanitizeCloudSettings(cloudSettings_);
  } catch (const std::exception& exception) {
    projectManagerStatus_ = "Project settings could not be read: " + std::string(exception.what());
  }
}

void EditorLayer::renderProjectManager(Scene& scene) {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  ImDrawList* background = ImGui::GetBackgroundDrawList();
  background->AddRectFilled({0.0F, 0.0F}, display, IM_COL32(10, 12, 20, 255));
  ImGui::SetNextWindowPos({display.x * 0.5F, display.y * 0.5F}, ImGuiCond_Always, {0.5F, 0.5F});
  ImGui::SetNextWindowSize({std::min(display.x - 40.0F, 900.0F),
                            std::min(display.y - 40.0F, 650.0F)}, ImGuiCond_Always);
  ImGui::Begin("RAGE Project Manager", nullptr,
               ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
               ImGuiWindowFlags_NoSavedSettings);
  ImGui::TextColored({0.72F, 0.60F, 1.0F, 1.0F}, "RAGE ENGINE");
  ImGui::SameLine();
  ImGui::TextDisabled("PC EDITION  |  PROJECT LAUNCHER");
  ImGui::Separator();

  if (ImGui::BeginTabBar("ProjectManagerTabs")) {
    if (ImGui::BeginTabItem("Create Project")) {
      ImGui::TextWrapped("Create a clean, isolated RAGE project with its own Assets, Config, Builds and Cache folders.");
      ImGui::Spacing();
      ImGui::TextUnformatted("PROJECT NAME");
      ImGui::SetNextItemWidth(-1.0F);
      ImGui::InputText("##NewProjectName", newProjectName_.data(), newProjectName_.size());
      ImGui::TextUnformatted("LOCATION");
      ImGui::SetNextItemWidth(-110.0F);
      ImGui::InputText("##NewProjectLocation", newProjectLocation_.data(), newProjectLocation_.size());
      ImGui::SameLine();
      if (ImGui::Button("Browse...")) {
        if (const auto folder = chooseProjectParentFolder()) {
          const std::string path = folder->string();
          std::fill(newProjectLocation_.begin(), newProjectLocation_.end(), '\0');
          std::copy_n(path.c_str(), std::min(path.size(), newProjectLocation_.size() - 1U),
                      newProjectLocation_.data());
        }
      }
      ImGui::Spacing();
      if (ImGui::Button("CREATE PROJECT", {-1.0F, 38.0F})) createNewProject(scene);
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Open Project")) {
      ImGui::TextWrapped("Choose the RAGEProject.json manifest inside an existing project.");
      if (ImGui::Button("OPEN EXISTING PROJECT...", {-1.0F, 38.0F})) {
        if (const auto file = chooseProjectManifestFile()) openProject(scene, *file);
      }
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Recent Projects")) {
      if (recentProjects_.empty()) ImGui::TextDisabled("No recent projects yet.");
      if (ImGui::BeginChild("RecentProjectList", {0.0F, 360.0F}, true)) {
        for (const auto& manifest : recentProjects_) {
          const std::string label = manifest.parent_path().filename().string() +
                                    "##" + manifest.string();
          if (ImGui::Selectable(label.c_str(), false)) openProject(scene, manifest);
          ImGui::TextDisabled("%s", manifest.parent_path().string().c_str());
        }
      }
      ImGui::EndChild();
      if (ImGui::Button("Refresh Recent Projects")) loadRecentProjects();
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }
  if (!projectManagerStatus_.empty()) {
    ImGui::Separator();
    ImGui::TextWrapped("%s", projectManagerStatus_.c_str());
  }
  ImGui::End();
}

void EditorLayer::renderToolbar(Scene& scene, AudioSystem& audio) {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowPos({0.0F, 0.0F});
  ImGui::SetNextWindowSize({display.x, 42.0F});
  ImGui::Begin("RAGE Main Toolbar", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
               ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
               ImGuiWindowFlags_MenuBar);
  if (ImGui::BeginMenuBar()) {
    ImGui::TextColored({0.70F, 0.58F, 1.0F, 1.0F}, "RAGE");
    ImGui::SameLine();
    if (ImGui::BeginMenu("File")) {
      const bool canEditScene = !playModeSession_.isPlaying();
      if (ImGui::MenuItem("Save Scene", "Ctrl+S", false, canEditScene)) saveScene(scene);
      if (ImGui::MenuItem("Reload Scene", nullptr, false, canEditScene)) loadScene(scene);
      ImGui::Separator();
      if (ImGui::MenuItem("Project Manager", nullptr, false, canEditScene)) {
        saveScene(scene);
        saveProjectSettings();
        saveUiCanvas();
        audio.stop();
        projectManagerOpen_ = true;
        projectLoaded_ = false;
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Exit")) {
        // Close the application through GLFW; Engine performs the normal save path.
        if (GLFWwindow* window = glfwGetCurrentContext())
          glfwSetWindowShouldClose(window, GLFW_TRUE);
      }
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
      const bool canEditScene = !playModeSession_.isPlaying();
      const bool canUndo = canEditScene && !undoHistory_.empty();
      const bool canRedo = canEditScene && !redoHistory_.empty();
      if (ImGui::MenuItem("Undo", "Ctrl+Z", false, canUndo)) {
        EditorCommand command = std::move(undoHistory_.back());
        undoHistory_.pop_back();
        applySceneSnapshot(scene, command.before);
        redoHistory_.push_back(std::move(command));
      }
      if (ImGui::MenuItem("Redo", "Ctrl+Y", false, canRedo)) {
        EditorCommand command = std::move(redoHistory_.back());
        redoHistory_.pop_back();
        applySceneSnapshot(scene, command.after);
        undoHistory_.push_back(std::move(command));
      }
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Project")) {
      if (ImGui::MenuItem("Save All", nullptr, false, !playModeSession_.isPlaying())) {
        saveScene(scene);
        saveProjectSettings();
        saveUiCanvas();
      }
      if (ImGui::MenuItem("Open Project Folder")) {
        try {
          const std::string command = "explorer \"" + activeProjectPath_.string() + "\"";
          std::system(command.c_str());
        } catch (...) {
          statusMessage_ = "Could not open the project folder.";
        }
      }
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Window")) {
      if (ImGui::MenuItem("UI Designer")) uiDesignerVisible_ = true;
      if (ImGui::MenuItem("Lua Script Editor", nullptr, scriptEditorVisible_))
        scriptEditorVisible_ = true;
      if (ImGui::MenuItem("Script Console", nullptr, scriptConsoleVisible_))
        scriptConsoleVisible_ = true;
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help")) {
      ImGui::TextDisabled("RAGE Engine PC Edition 0.21");
      ImGui::TextDisabled("Vulkan renderer | C++20 | Lua 5.4");
      ImGui::TextDisabled("Project-based 2D / 3D game engine");
      ImGui::EndMenu();
    }
    ImGui::SameLine();
    const float playControlsX = std::max(
      ImGui::GetCursorPosX(), (display.x - 170.0F) * 0.5F);
    ImGui::SetCursorPosX(playControlsX);
    if (playModeSession_.isPlaying()) {
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55F, 0.12F, 0.12F, 1.0F));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.72F, 0.16F, 0.16F, 1.0F));
      ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.42F, 0.08F, 0.08F, 1.0F));
      if (ImGui::Button("Stop", {64.0F, 24.0F})) stopRequestPending_ = true;
      ImGui::PopStyleColor(3);
      ImGui::SameLine();
      ImGui::TextColored({1.0F, 0.42F, 0.32F, 1.0F}, "PLAYING");
    } else {
      if (ImGui::Button("Play", {64.0F, 24.0F})) playRequestPending_ = true;
      ImGui::SameLine();
      ImGui::TextColored({0.44F, 0.82F, 0.58F, 1.0F}, "EDIT MODE");
    }
    ImGui::SameLine();
    ImGui::TextDisabled("| %s", scenePath_.c_str());
    ImGui::EndMenuBar();
  }
  ImGui::End();
}

void EditorLayer::renderHierarchy(Scene& scene, AudioSystem& audio, ScriptSystem& scripts, float width, float height) {
  ImGui::SetNextWindowPos({0.0F, 44.0F}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({width, height}, ImGuiCond_FirstUseEver);
  ImGui::Begin("Workspace", nullptr, Panel);
  ImGui::TextDisabled("PROJECT / MAIN SCENE");
  ImGui::Separator();

  if (ImGui::BeginTabBar("RAGE Workspace Tabs")) {
    if (ImGui::BeginTabItem("OBJECTS")) {
      if (ImGui::Button("+ Primitive", {width * 0.46F, 28.0F})) ImGui::OpenPopup("RAGE Primitive Catalog");
      if (ImGui::BeginPopup("RAGE Primitive Catalog")) {
        const auto addPrimitive = [&](PrimitiveType type) {
          const SceneSnapshot before = scene.snapshot();
          auto& entity = scene.createEntity(primitiveName(type), EntityKind::Mesh);
          entity.meshRenderer->geometry = createPrimitiveGeometry(type);
          entity.meshRenderer->assetPath = std::string("builtin://") + primitiveName(type);
          selectedEntity_ = entity.id;
          recordCommand(scene, before, std::string("Create ") + primitiveName(type));
          statusMessage_ = std::string(primitiveName(type)) + " created";
          ImGui::CloseCurrentPopup();
        };
        if (ImGui::MenuItem("Cube")) addPrimitive(PrimitiveType::Cube);
        if (ImGui::MenuItem("Plane")) addPrimitive(PrimitiveType::Plane);
        if (ImGui::MenuItem("UV Sphere")) addPrimitive(PrimitiveType::UvSphere);
        if (ImGui::MenuItem("Cylinder")) addPrimitive(PrimitiveType::Cylinder);
        if (ImGui::MenuItem("Cone")) addPrimitive(PrimitiveType::Cone);
        if (ImGui::MenuItem("Torus")) addPrimitive(PrimitiveType::Torus);
        ImGui::EndPopup();
      }
      ImGui::SameLine();
      if (ImGui::Button("+ Empty", {width * 0.46F, 28.0F})) {
        const SceneSnapshot before = scene.snapshot();
        auto& entity = scene.createEntity("Empty", EntityKind::Empty);
        selectedEntity_ = entity.id;
        recordCommand(scene, before, "Create empty entity");
        statusMessage_ = "Empty created";
      }

      if (selectedEntity_ != 0) {
        const Entity* selected = scene.findEntity(selectedEntity_);
        if (selected && selected->parentId != 0 && ImGui::Button("UNPARENT SELECTED", {-1.0F, 24.0F})) {
          const SceneSnapshot before = scene.snapshot();
          if (scene.setParent(selectedEntity_, 0, true)) {
            recordCommand(scene, before, "Unparent entity");
            statusMessage_ = "Entity unparented";
          }
        }
      }

      ImGui::Separator();
      ImGui::TextDisabled("SCENE HIERARCHY  |  DRAG ONTO AN OBJECT TO PARENT");
      if (ImGui::BeginChild("HierarchyItems", {0.0F, -36.0F}, true)) {
        const auto drawEntityNode = [&](auto&& self, std::uint64_t entityId) -> void {
          const Entity* entity = scene.findEntity(entityId);
          if (!entity) return;
          const auto children = scene.childrenOf(entityId);
          const bool hasChildren = !children.empty();

          std::string componentSuffix;
          if (entity->meshRenderer) componentSuffix += " [Mesh]";
          if (entity->camera) componentSuffix += " [Camera]";
          if (entity->directionalLight) componentSuffix += " [Light]";
          const std::string label = entity->name + componentSuffix;
          ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                                     ImGuiTreeNodeFlags_SpanAvailWidth;
          if (!hasChildren) flags |= ImGuiTreeNodeFlags_Leaf;
          if (selectedEntity_ == entityId) flags |= ImGuiTreeNodeFlags_Selected;

          const bool open = ImGui::TreeNodeEx(
            reinterpret_cast<void*>(static_cast<std::uintptr_t>(entityId)),
            flags, "%s%s", entity->visible ? "" : "[Hidden] ", label.c_str());
          if (ImGui::IsItemClicked()) selectedEntity_ = entityId;
          if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("ID %llu | Parent %llu",
              static_cast<unsigned long long>(entity->id),
              static_cast<unsigned long long>(entity->parentId));
          }

          if (ImGui::BeginDragDropSource()) {
            const std::uint64_t payloadId = entityId;
            ImGui::SetDragDropPayload("RAGE_ENTITY", &payloadId, sizeof(payloadId));
            ImGui::Text("Move under: %s", entity->name.c_str());
            ImGui::EndDragDropSource();
          }
          if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("RAGE_ENTITY")) {
              if (payload->DataSize == sizeof(std::uint64_t)) {
                std::uint64_t childId = 0;
                std::memcpy(&childId, payload->Data, sizeof(childId));
                const SceneSnapshot before = scene.snapshot();
                if (scene.setParent(childId, entityId, true)) {
                  recordCommand(scene, before, "Parent entity");
                  statusMessage_ = "Parent relationship updated";
                } else {
                  statusMessage_ = "Parenting blocked: cycle or world transform would require unsupported shear";
                }
              }
            }
            ImGui::EndDragDropTarget();
          }

          if (hasChildren && open) {
            for (const auto childId : children) self(self, childId);
            ImGui::TreePop();
          }
        };

        for (const auto rootId : scene.childrenOf(0)) drawEntityNode(drawEntityNode, rootId);

        if (ImGui::GetCursorPosY() < ImGui::GetWindowHeight()) {
          ImGui::Separator();
          ImGui::TextDisabled("Drag a hierarchy item onto another item to create a parent.");
        }
      }
      ImGui::EndChild();

      if (ImGui::Button("Delete Selected", {-1.0F, 27.0F})) {
        const SceneSnapshot before = scene.snapshot();
        if (scene.destroyEntity(selectedEntity_)) {
          selectedEntity_ = scene.entities().empty() ? 0 : scene.entities().front().id;
          gizmoDragging_ = false;
          gizmoDragAxis_ = GizmoAxis::None;
          gizmoDragPlane_ = GizmoPlane::None;
          recordCommand(scene, before, "Delete entity");
          statusMessage_ = "Object deleted; children were preserved in the hierarchy";
        } else {
          statusMessage_ = "Delete blocked: child transforms cannot be represented safely as TRS under the new parent";
        }
      }
      ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("SCRIPTS")) {
      ImGui::TextDisabled("LUA 5.4 | ENTITY BEHAVIOURS");
      Entity* scriptTarget = scene.findEntity(selectedEntity_);
      if (!scriptTarget) {
        ImGui::TextWrapped("Select an entity in the hierarchy to attach or edit its behaviour.");
      } else {
        ImGui::Text("Target: %s  (ID %llu)", scriptTarget->name.c_str(),
                    static_cast<unsigned long long>(scriptTarget->id));
        bool hasScript = scriptTarget->script.has_value();
        if (ImGui::Checkbox("Script Component", &hasScript)) {
          if (hasScript) {
            scriptTarget->script.emplace();
            scriptTarget->script->enabled = true;
          } else {
            scriptTarget->script.reset();
            scripts.detach(scriptTarget->id);
          }
          saveScene(scene);
        }

        if (!scriptTarget->script || scriptTarget->script->assetPath.empty()) {
          ImGui::TextWrapped("Attach a Lua file to give this entity its own lifecycle and transformation API.");
          if (ImGui::Button("CREATE LUA SCRIPT", {-1.0F, 32.0F})) {
            try {
              const auto folder = activeProjectPath_ / "Assets" / "Scripts";
              std::filesystem::create_directories(folder);
              std::string stem = safeScriptStem(scriptTarget->name);
              auto path = folder / (stem + ".lua");
              unsigned int suffix = 1;
              while (std::filesystem::exists(path)) {
                path = folder / (stem + "_" + std::to_string(suffix++) + ".lua");
              }
              std::ofstream output(path, std::ios::binary | std::ios::trunc);
              output << "-- RAGE Engine Lua 5.4 behaviour\n"
                        "-- WASD moves this entity. Add this component to a scene object.\n"
                        "-- Docs: docs/SCRIPTING_GUIDE.md\n\n"
                        "local moveSpeed = 4.0\n\n"
                        "function on_create()\n"
                        "    rage.log(\"INFO\", \"Created behaviour: \" .. rage.entity.get_name())\n"
                        "end\n\n"
                        "function on_update(dt)\n"
                        "    local x, y, z = 0.0, 0.0, 0.0\n"
                        "    if rage.input.key_down(rage.input.KEY_W) then z = z - 1.0 end\n"
                        "    if rage.input.key_down(rage.input.KEY_S) then z = z + 1.0 end\n"
                        "    if rage.input.key_down(rage.input.KEY_A) then x = x - 1.0 end\n"
                        "    if rage.input.key_down(rage.input.KEY_D) then x = x + 1.0 end\n"
                        "    local length = math.sqrt(x*x + z*z)\n"
                        "    if length > 0.0 then\n"
                        "        rage.entity.translate((x/length)*moveSpeed*dt, y, (z/length)*moveSpeed*dt)\n"
                        "    end\n"
                        "end\n\n"
                        "function on_destroy()\n"
                        "    rage.log(\"INFO\", \"Destroyed behaviour: \" .. rage.entity.get_name())\n"
                        "end\n";
              if (!output) throw std::runtime_error("Could not write Lua script file.");
              scriptTarget->script.emplace();
              scriptTarget->script->assetPath = std::filesystem::absolute(path).string();
              scriptTarget->script->enabled = true;
              saveScene(scene);
              scriptEditorPath_ = path;
              std::ifstream input(path, std::ios::binary);
              const std::string source((std::istreambuf_iterator<char>(input)),
                                       std::istreambuf_iterator<char>());
              std::fill(scriptEditorBuffer_.begin(), scriptEditorBuffer_.end(), '\0');
              std::copy_n(source.c_str(), std::min(source.size(), scriptEditorBuffer_.size() - 1U),
                          scriptEditorBuffer_.data());
              scriptEditorVisible_ = true;
              statusMessage_ = "Created Lua behaviour " + path.filename().string();
            } catch (const std::exception& exception) {
              statusMessage_ = "Lua script creation failed: " + std::string(exception.what());
            }
          }
          if (ImGui::Button("ASSIGN EXISTING LUA FILE...", {-1.0F, 28.0F})) {
            if (const auto selectedFile = chooseLuaFile()) {
              try {
                const auto folder = activeProjectPath_ / "Assets" / "Scripts";
                std::filesystem::create_directories(folder);
                auto destination = folder / selectedFile->filename();
                if (std::filesystem::exists(destination)) {
                  unsigned int suffix = 1;
                  const auto stem = selectedFile->stem().string();
                  do { destination = folder / (stem + "_" + std::to_string(suffix++) + ".lua"); }
                  while (std::filesystem::exists(destination));
                }
                std::filesystem::copy_file(*selectedFile, destination);
                scriptTarget->script.emplace();
                scriptTarget->script->assetPath = std::filesystem::absolute(destination).string();
                scriptTarget->script->enabled = true;
                saveScene(scene);
                statusMessage_ = "Assigned " + destination.filename().string();
              } catch (const std::exception& exception) {
                statusMessage_ = "Could not assign Lua script: " + std::string(exception.what());
              }
            }
          }
        } else {
          ImGui::TextWrapped("%s", scriptTarget->script->assetPath.c_str());
          ImGui::Checkbox("Enabled", &scriptTarget->script->enabled);
          const ScriptStatus* runtimeStatus = scripts.status(scriptTarget->id);
          if (runtimeStatus) {
            ImGui::TextColored(runtimeStatus->enabled ? ImVec4(0.35F,0.85F,0.55F,1.0F)
                                                       : ImVec4(1.0F,0.38F,0.32F,1.0F),
                               "%s", runtimeStatus->enabled ? "RUNNING / ENABLED" : "DISABLED / ERROR");
            if (!runtimeStatus->lastError.empty()) ImGui::TextWrapped("Runtime error: %s", runtimeStatus->lastError.c_str());
          } else {
            ImGui::TextDisabled("Waiting for the next simulation update to load the Lua runtime.");
          }
          if (ImGui::Button("OPEN SCRIPT EDITOR", {-1.0F, 30.0F})) {
            scriptEditorPath_ = std::filesystem::u8path(scriptTarget->script->assetPath);
            std::ifstream input(scriptEditorPath_, std::ios::binary);
            if (!input) statusMessage_ = "Could not open the assigned Lua file.";
            else {
              const std::string source((std::istreambuf_iterator<char>(input)),
                                       std::istreambuf_iterator<char>());
              if (source.size() >= scriptEditorBuffer_.size()) {
                statusMessage_ = "Lua file is larger than the 64 KiB editor buffer.";
              } else {
                std::fill(scriptEditorBuffer_.begin(), scriptEditorBuffer_.end(), '\0');
                std::copy_n(source.c_str(), source.size(), scriptEditorBuffer_.data());
                scriptEditorVisible_ = true;
              }
            }
          }
          if (ImGui::Button("RELOAD SCRIPT", {-1.0F, 28.0F})) {
            if (!playModeSession_.isPlaying()) {
              statusMessage_ = "Lua script will load when Play starts.";
            } else {
              std::string reloadError;
              if (!scripts.reloadLua(scriptTarget->id, scene, &reloadError))
                statusMessage_ = "Lua reload failed: " + reloadError;
              else statusMessage_ = "Lua script reloaded.";
            }
          }
          if (ImGui::Button("REMOVE SCRIPT COMPONENT", {-1.0F, 28.0F})) {
            const std::uint64_t targetId = scriptTarget->id;
            scripts.detach(targetId);
            // on_destroy is allowed to mutate the scene, so never reuse the
            // pre-callback pointer after detaching the runtime behavior.
            if (Entity* currentTarget = scene.findEntity(targetId)) {
              currentTarget->script.reset();
            }
            saveScene(scene);
          }
        }
      }
      ImGui::Separator();
      ImGui::TextDisabled("RAGE LUA API");
      ImGui::BulletText("rage.entity.get_position() / set_position(x,y,z)");
      ImGui::BulletText("rage.entity.translate(x,y,z) / set_rotation(x,y,z)");
      ImGui::BulletText("Pass entityId first to target another scene entity.");
      ImGui::BulletText("rage.entity.set_scale(x,y,z) / get_name()");
      ImGui::BulletText("rage.input.key_down(KEY_W), mouse_*(), gamepad_*()");
      ImGui::BulletText("rage.scene.create_entity(name) / destroy_entity(id)");
      ImGui::BulletText("rage.events.emit(name, payload) -> on_event(name, payload, senderId)");
      ImGui::BulletText("rage.time.delta_time() / elapsed_seconds() / frame_index()");
      ImGui::BulletText("rage.delta_time() / rage.log(message)");
      ImGui::TextWrapped("Each entity runs in an independent Lua state. Standard file, OS, package and debug libraries are disabled; callbacks have an instruction budget.");
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("SCENE")) {
      ImGui::TextDisabled("SCENE FILE");
      if (ImGui::Button("Save Main Scene", {-1.0F, 28.0F})) saveScene(scene);
      if (ImGui::Button("Load Main Scene", {-1.0F, 28.0F})) loadScene(scene);
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("LIGHTS")) {
      ImGui::TextDisabled("LIGHT COMPONENTS");
      if (ImGui::Button("+ Directional Light", {-1.0F, 28.0F})) {
        const SceneSnapshot before = scene.snapshot();
        auto& entity = scene.createEntity("Directional Light", EntityKind::DirectionalLight);
        selectedEntity_ = entity.id;
        recordCommand(scene, before, "Create directional light");
      }
      for (const auto& entity : scene.entities()) {
        if (entity.directionalLight &&
            ImGui::Selectable(entity.name.c_str(), selectedEntity_ == entity.id)) {
          selectedEntity_ = entity.id;
        }
      }
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("UI")) {
      ImGui::TextDisabled("2D GAME UI COMPOSER");
      ImGui::TextWrapped("Create HUDs, menus, buttons, images, sliders and responsive panels. The canvas is saved separately from the 3D scene.");
      if (ImGui::Button("OPEN UI DESIGNER", {-1.0F, 32.0F})) uiDesignerVisible_ = true;
      if (ImGui::Button("SAVE UI CANVAS", {-1.0F, 28.0F})) saveUiCanvas();
      ImGui::TextDisabled("%zu elements | %s", uiCanvas_.elements().size(),
        (activeProjectPath_ / "Assets/UI/Main.rageui.json").string().c_str());
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("CLOUDS")) {
      ImGui::TextDisabled("NUBIS-STYLE 3D VOLUMETRIC CLOUDS");
      ImGui::Checkbox("Enable Volumetric Clouds", &cloudSettings_.enabled);
      const char* qualityNames[] = {"Low", "Medium", "High", "Ultra"};
      int quality = static_cast<int>(cloudSettings_.quality);
      if (ImGui::Combo("Cloud Quality", &quality, qualityNames, IM_ARRAYSIZE(qualityNames))) {
        cloudSettings_.quality = static_cast<render::CloudQuality>(quality);
        cloudSettings_ = render::sanitizeCloudSettings(cloudSettings_);
      }
      ImGui::BeginDisabled(!cloudSettings_.enabled);
      ImGui::SliderFloat("Cloud Coverage", &cloudSettings_.coverage, 0.0F, 1.0F, "%.2f");
      ImGui::SliderFloat("Cloud Density", &cloudSettings_.density, 0.05F, 2.5F, "%.2f");
      ImGui::SliderFloat("Cloud Base Altitude", &cloudSettings_.baseAltitude, 2.0F, 500.0F, "%.1f m");
      ImGui::SliderFloat("Cloud Layer Thickness", &cloudSettings_.thickness, 4.0F, 240.0F, "%.1f m");
      ImGui::SliderFloat("Wind Speed", &cloudSettings_.windSpeed, 0.0F, 30.0F, "%.2f m/s");
      ImGui::SliderFloat2("Wind Direction", &cloudSettings_.windDirection.x, -1.0F, 1.0F, "%.2f");
      ImGui::SliderFloat("3D Detail Scale", &cloudSettings_.detailScale, 0.2F, 4.0F, "%.2f");
      ImGui::SliderFloat("Silver Lining", &cloudSettings_.silverLining, 0.0F, 2.0F, "%.2f");
      ImGui::SliderFloat("Ambient Cloud Light", &cloudSettings_.ambientMultiplier, 0.0F, 3.0F, "%.2f");
      ImGui::EndDisabled();
      cloudSettings_ = render::sanitizeCloudSettings(cloudSettings_);
      ImGui::Separator();
      ImGui::TextWrapped("The sky is raymarched through a 3D density field. Quality presets adjust view/light steps; clouds self-shadow along the sun direction and composite in HDR.");
      if (ImGui::Button("RESET CLOUD SETTINGS")) cloudSettings_ = render::VolumetricCloudSettings{};
      if (ImGui::Button("SAVE CLOUD SETTINGS")) saveProjectSettings();
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("EFFECTS")) {
      ImGui::TextDisabled("REAL-TIME SCREEN-SPACE EFFECTS");
      ImGui::Checkbox("Screen Space Reflections (SSR)", &screenSpaceSettings_.reflectionsEnabled);
      ImGui::BeginDisabled(!screenSpaceSettings_.reflectionsEnabled);
      ImGui::SliderFloat("SSR Distance", &screenSpaceSettings_.reflectionMaxDistance, 2.0F, 200.0F, "%.0f m");
      ImGui::SliderFloat("SSR Thickness", &screenSpaceSettings_.reflectionThickness, 0.01F, 1.0F, "%.2f");
      ImGui::SliderFloat("SSR Strength", &screenSpaceSettings_.reflectionStrength, 0.0F, 2.0F, "%.2f");
      ImGui::EndDisabled();
      ImGui::Separator();
      ImGui::Checkbox("Screen Space Indirect Lighting (SSGI)", &screenSpaceSettings_.indirectLightingEnabled);
      ImGui::BeginDisabled(!screenSpaceSettings_.indirectLightingEnabled);
      ImGui::SliderFloat("SSGI Radius", &screenSpaceSettings_.indirectRadiusPixels, 8.0F, 128.0F, "%.0f px");
      ImGui::SliderFloat("SSGI Strength", &screenSpaceSettings_.indirectStrength, 0.0F, 2.0F, "%.2f");
      ImGui::SliderFloat("SSGI Temporal History", &screenSpaceSettings_.indirectHistoryWeight, 0.0F, 0.95F, "%.2f");
      ImGui::EndDisabled();
      ImGui::Separator();
      ImGui::TextDisabled("HDR DISPLAY");
      ImGui::SliderFloat("Exposure EV", &exposureEv_, -5.0F, 5.0F, "%.2f");
      if (ImGui::Button("Reset Effects")) {
        screenSpaceSettings_ = render::ScreenSpaceSettings{};
        exposureEv_ = 0.0F;
      }
      ImGui::TextWrapped("SSR and SSGI are raster screen-space effects. Their current implementation does not require hardware ray tracing.");
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("AUDIO")) {
      ImGui::TextDisabled("PROJECT AUDIO ASSETS");
      ImGui::TextWrapped("Import WAV files into this project's Assets/Audio folder, audition them, and control the preview channel.");
      if (ImGui::Button("IMPORT WAV...")) {
        if (const auto selectedFile = chooseWaveFile()) {
          try {
            const auto audioFolder = activeProjectPath_ / "Assets" / "Audio";
            std::filesystem::create_directories(audioFolder);
            auto destination = audioFolder / selectedFile->filename();
            std::error_code pathError;
            const auto sourceCanonical = std::filesystem::weakly_canonical(*selectedFile, pathError);
            pathError.clear();
            const auto destinationCanonical = std::filesystem::weakly_canonical(destination, pathError);
            const bool sameFile = !pathError && sourceCanonical == destinationCanonical;
            if (!sameFile && std::filesystem::exists(destination)) {
              const auto stem = selectedFile->stem().string();
              const auto extension = selectedFile->extension().string();
              unsigned int suffix = 1;
              do {
                destination = audioFolder / (stem + "_" + std::to_string(suffix++) + extension);
              } while (std::filesystem::exists(destination));
            }
            if (!sameFile) {
              std::filesystem::copy_file(*selectedFile, destination, std::filesystem::copy_options::none);
            }
            audioPreviewPath_ = destination.string();
            statusMessage_ = "Imported audio asset " + destination.filename().string();
          } catch (const std::exception& exception) {
            statusMessage_ = "Audio import failed: " + std::string(exception.what());
          }
        }
      }
      ImGui::SameLine();
      if (ImGui::Button("CHOOSE WAV...")) {
        if (const auto selectedFile = chooseWaveFile()) audioPreviewPath_ = selectedFile->string();
      }
      ImGui::Separator();
      ImGui::TextWrapped("Preview: %s", audioPreviewPath_.empty() ? "No WAV selected" : audioPreviewPath_.c_str());
      ImGui::Checkbox("Loop Preview", &audioLooping_);
      if (ImGui::Button("PLAY", {82.0F, 28.0F})) {
        std::string audioError;
        if (audioPreviewPath_.empty()) statusMessage_ = "Choose or import a WAV file first.";
        else if (audio.playWave(audioPreviewPath_, audioLooping_, audioPreviewVolume_, &audioError))
          statusMessage_ = "Playing " + std::filesystem::path(audioPreviewPath_).filename().string();
        else statusMessage_ = "Audio preview failed: " + audioError;
      }
      ImGui::SameLine();
      if (audio.isPaused()) {
        if (ImGui::Button("RESUME", {82.0F, 28.0F})) {
          std::string audioError;
          if (!audio.resume(&audioError)) statusMessage_ = audioError;
        }
      } else {
        ImGui::BeginDisabled(!audio.isPlaying());
        if (ImGui::Button("PAUSE", {82.0F, 28.0F})) {
          std::string audioError;
          if (!audio.pause(&audioError)) statusMessage_ = audioError;
        }
        ImGui::EndDisabled();
      }
      ImGui::SameLine();
      if (ImGui::Button("STOP", {82.0F, 28.0F})) {
        audio.stop();
        statusMessage_ = "Audio preview stopped.";
      }
      if (ImGui::SliderFloat("Preview Volume", &audioPreviewVolume_, 0.0F, 1.0F, "%.2f")) {
        std::string audioError;
        if (!audio.setVolume(audioPreviewVolume_, &audioError)) statusMessage_ = audioError;
      }
      ImGui::TextDisabled("Backend: Windows MCI | WAV preview channel");
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("CONFIG")) {
      ImGui::TextDisabled("PROJECT AND EDITOR CONFIGURATION");
      ImGui::TextWrapped("Project: %s", activeProjectPath_.string().c_str());
      ImGui::SliderFloat("Editor UI Scale", &uiScale_, 0.75F, 1.50F, "%.2f");
      if (ImGui::SliderFloat("Default Audio Preview Volume", &audioPreviewVolume_, 0.0F, 1.0F, "%.2f")) {
        std::string audioError;
        if (!audio.setVolume(audioPreviewVolume_, &audioError)) statusMessage_ = audioError;
      }
      ImGui::Separator();
      ImGui::TextDisabled("Rendering configuration is saved per project, including CSM/PCSS, SSR and SSGI values.");
      if (ImGui::Button("SAVE PROJECT SETTINGS", {-1.0F, 30.0F})) saveProjectSettings();
      ImGui::BeginDisabled(playModeSession_.isPlaying());
      if (ImGui::Button("OPEN PROJECT MANAGER", {-1.0F, 30.0F})) {
        saveScene(scene);
        saveProjectSettings();
        audio.stop();
        projectManagerOpen_ = true;
        projectLoaded_ = false;
        projectManagerStatus_.clear();
      }
      ImGui::EndDisabled();
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }
  ImGui::End();
}
void EditorLayer::renderInspector(Scene& scene, float width, float height, float x) {
  ImGui::SetNextWindowPos({x, 44.0F}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({width, height}, ImGuiCond_FirstUseEver);
  ImGui::Begin("Inspector", nullptr, Panel);
  const auto renderGlobalSettings = [this, &scene]() {
    if (ImGui::CollapsingHeader("Render Settings", ImGuiTreeNodeFlags_DefaultOpen)) {
      ImGui::TextDisabled("HDR DISPLAY EXPOSURE");
      ImGui::SliderFloat("Exposure (EV)", &exposureEv_, -5.0F, 5.0F, "%.2f EV");
      ImGui::TextWrapped("Exposure is applied to linear HDR scene color before ACES tone mapping. Material values remain unchanged.");
      if (ImGui::Button("Reset Exposure")) exposureEv_ = 0.0F;

      ImGui::Separator();
      const auto preserveCustomShadowResolution = [this]() {
        if (shadowSettings_.qualityPreset != render::ShadowQualityPreset::Custom) {
          shadowSettings_.customResolution = render::shadowResolutionForQuality(shadowSettings_);
          shadowSettings_.qualityPreset = render::ShadowQualityPreset::Custom;
        }
      };
      ImGui::TextDisabled("DIRECTIONAL CSM | FOUR STABLE CASCADES");
      const char* shadowQualityNames[] = {"Low (1024)", "Medium (2048)", "High (4096)", "Ultra (4096 + PCSS)", "Custom"};
      int shadowQuality = static_cast<int>(shadowSettings_.qualityPreset);
      if (ImGui::Combo("Shadow Quality", &shadowQuality, shadowQualityNames,
                       IM_ARRAYSIZE(shadowQualityNames))) {
        render::applyShadowQualityPreset(
          shadowSettings_, static_cast<render::ShadowQualityPreset>(shadowQuality));
      }
      const char* shadowFilterNames[] = {"Hard", "Poisson PCF", "PCSS (soft area shadows)"};
      int shadowFilter = static_cast<int>(shadowSettings_.filter);
      if (ImGui::Combo("Shadow Filter", &shadowFilter, shadowFilterNames,
                       IM_ARRAYSIZE(shadowFilterNames))) {
        shadowSettings_.filter = static_cast<render::ShadowFilter>(shadowFilter);
        preserveCustomShadowResolution();
      }
      ImGui::SliderFloat("Shadow Distance", &shadowSettings_.maxDistance, 50.0F, 1000.0F, "%.0f m");
      ImGui::SliderFloat("Split Lambda", &shadowSettings_.splitLambda, 0.0F, 1.0F, "%.2f");
      ImGui::SliderFloat("Cascade Blend", &shadowSettings_.cascadeBlend, 0.0F, 0.25F, "%.2f");
      ImGui::SliderFloat("Shadow Depth Bias", &shadowSettings_.depthBias, 0.00005F, 0.003F, "%.5f");
      ImGui::SliderFloat("Shadow Normal Bias (texels)", &shadowSettings_.normalBias, 0.0F, 1.5F, "%.2f");
      int pcfRadius = static_cast<int>(shadowSettings_.pcfRadius);
      if (ImGui::SliderInt("PCF Radius", &pcfRadius, 0, 3)) {
        shadowSettings_.pcfRadius = static_cast<std::uint32_t>(pcfRadius);
        preserveCustomShadowResolution();
      }
      ImGui::BeginDisabled(shadowSettings_.filter != render::ShadowFilter::PCSS);
      if (ImGui::SliderFloat("PCSS Light Size (texels)", &shadowSettings_.pcssLightSize,
                             0.5F, 16.0F, "%.1f")) preserveCustomShadowResolution();
      int blockerSamples = static_cast<int>(shadowSettings_.pcssBlockerSamples);
      if (ImGui::SliderInt("PCSS Blocker Samples", &blockerSamples, 4, 32)) {
        shadowSettings_.pcssBlockerSamples = static_cast<std::uint32_t>(blockerSamples);
        preserveCustomShadowResolution();
      }
      int filterSamples = static_cast<int>(shadowSettings_.pcssFilterSamples);
      if (ImGui::SliderInt("PCSS Filter Samples", &filterSamples, 4, 32)) {
        shadowSettings_.pcssFilterSamples = static_cast<std::uint32_t>(filterSamples);
        preserveCustomShadowResolution();
      }
      ImGui::EndDisabled();
      ImGui::Checkbox("Show Cascade Colors", &shadowSettings_.debugCascadeColors);
      ImGui::TextDisabled("Active map: %u x %u per cascade | 4 cascades",
                          render::shadowResolutionForQuality(shadowSettings_),
                          render::shadowResolutionForQuality(shadowSettings_));
      ImGui::TextDisabled("CSM uses stable texel snapping and per-cascade caster depth fitting.");
      if (ImGui::Button("Reset CSM Settings")) shadowSettings_ = render::ShadowSettings{};

      ImGui::Separator();
      ImGui::TextDisabled("SCREEN-SPACE REFLECTIONS");
      ImGui::Checkbox("Enable SSR", &screenSpaceSettings_.reflectionsEnabled);
      ImGui::BeginDisabled(!screenSpaceSettings_.reflectionsEnabled);
      ImGui::SliderFloat("SSR Max Distance", &screenSpaceSettings_.reflectionMaxDistance,
                         2.0F, 200.0F, "%.0f m");
      ImGui::SliderFloat("SSR Thickness", &screenSpaceSettings_.reflectionThickness,
                         0.01F, 1.0F, "%.2f m");
      ImGui::SliderFloat("SSR Strength", &screenSpaceSettings_.reflectionStrength,
                         0.0F, 2.0F, "%.2f");
      ImGui::EndDisabled();

      ImGui::Separator();
      ImGui::TextDisabled("SCREEN-SPACE GLOBAL ILLUMINATION");
      ImGui::Checkbox("Enable SSGI", &screenSpaceSettings_.indirectLightingEnabled);
      ImGui::BeginDisabled(!screenSpaceSettings_.indirectLightingEnabled);
      ImGui::SliderFloat("SSGI Radius", &screenSpaceSettings_.indirectRadiusPixels,
                         8.0F, 128.0F, "%.0f px");
      ImGui::SliderFloat("SSGI Strength", &screenSpaceSettings_.indirectStrength,
                         0.0F, 2.0F, "%.2f");
      ImGui::SliderFloat("SSGI History Weight", &screenSpaceSettings_.indirectHistoryWeight,
                         0.0F, 0.95F, "%.2f");
      ImGui::EndDisabled();
      ImGui::TextWrapped("SSR uses a min-max depth hierarchy and falls back to environment IBL for off-screen hits. SSGI estimates one diffuse screen-space bounce and temporally reprojects compatible history using previous depth and world normals. Both run on raster-only GPUs without hardware ray tracing.");
      if (ImGui::Button("Reset Screen-Space Settings")) screenSpaceSettings_ = render::ScreenSpaceSettings{};
    }

    if (ImGui::CollapsingHeader("Sky & Atmosphere", ImGuiTreeNodeFlags_DefaultOpen)) {
      auto& sky = scene.skySettings();
      ImGui::TextDisabled("ZENITH COLOR, DAILY CYCLE AND ATMOSPHERIC HAZE");
      ImGui::Checkbox("Use daily sky palette", &sky.useTimePalette);
      const auto localTime = render::readLocalClock();
      bool followLocalTime = sky.useLocalTime;
      if (ImGui::Checkbox("Follow system local time", &followLocalTime)) {
        if (!followLocalTime && sky.useLocalTime) {
          sky.timeOfDayHours = localTime.hourOfDay;
        }
        sky.useLocalTime = followLocalTime;
      }
      ImGui::TextDisabled("System local time: %02d:%02d:%02d",
                          localTime.hour, localTime.minute, localTime.second);
      if (!sky.useLocalTime) {
        ImGui::SliderFloat("Time of day", &sky.timeOfDayHours, 0.0F, 23.99F, "%.2f h");
      }
      auto previewClock = localTime;
      if (!sky.useLocalTime) {
        previewClock.hourOfDay = std::clamp(sky.timeOfDayHours, 0.0F, 23.999F);
        previewClock.hour = static_cast<int>(previewClock.hourOfDay);
        const float previewMinutes =
          (previewClock.hourOfDay - static_cast<float>(previewClock.hour)) * 60.0F;
        previewClock.minute = static_cast<int>(previewMinutes);
        previewClock.second = static_cast<int>(
          (previewMinutes - static_cast<float>(previewClock.minute)) * 60.0F);
        previewClock.minuteOfDay = previewClock.hour * 60 + previewClock.minute;
      }
      const auto solarPreview = render::calculateSolarPosition(
        previewClock, sky.latitudeDegrees, sky.longitudeDegrees);
      ImGui::Text("Solar elevation: %.1f deg | true solar time: %02d:%02d",
        solarPreview.solarElevationRadians * 57.2957795F,
        static_cast<int>(solarPreview.solarTimeHours),
        static_cast<int>((solarPreview.solarTimeHours -
          std::floor(solarPreview.solarTimeHours)) * 60.0F));
      if (!sky.useTimePalette) {
        ImGui::ColorEdit3("Zenith color", &sky.zenithColorSrgb.x);
      }
      ImGui::ColorEdit3("Horizon edge color", &sky.horizonColorSrgb.x);
      ImGui::Separator();
      ImGui::TextDisabled("ZENITH PALETTE | sRGB");
      const auto applyPreset = [&sky, solarHour = solarPreview.solarTimeHours](
          const char* label, glm::vec3 color) {
        if (ImGui::Button(label, {-1.0F, 0.0F})) {
          sky.setZenithColorAtPaletteHour(color, 0.25F, solarHour);
        }
      };
      applyPreset("#8DA4BC | Cool blue-gray", render::srgbHexColor(0x8DA4BCU));
      applyPreset("#87CEEB | Sky Blue", render::srgbHexColor(0x87CEEBU));
      applyPreset("#89CFF0 | Celeste", render::srgbHexColor(0x89CFF0U));
      applyPreset("#93B4D7 | Morning blue", render::srgbHexColor(0x93B4D7U));
      applyPreset("#4179AF | Deep blue", render::srgbHexColor(0x4179AFU));
      applyPreset("#AEC6D2 | Pale blue-gray", render::srgbHexColor(0xAEC6D2U));
      applyPreset("#00BFFF | Deep Sky Blue", render::srgbHexColor(0x00BFFFU));
      applyPreset("#B2FFFF | Pure celestial", render::srgbHexColor(0xB2FFFFU));
      ImGui::Separator();
      ImGui::TextDisabled("SOLAR GEOGRAPHY");
      ImGui::SliderFloat("Latitude", &sky.latitudeDegrees, -90.0F, 90.0F, "%.3f deg");
      ImGui::SliderFloat("Longitude", &sky.longitudeDegrees, -180.0F, 180.0F, "%.3f deg");
      ImGui::TextDisabled("North/east positive. System UTC offset and daylight saving are detected automatically.");
      ImGui::Separator();
      ImGui::TextDisabled("ATMOSPHERIC CONDITIONS");
      ImGui::SliderFloat("Altitude", &sky.altitudeMeters, 0.0F, 30000.0F, "%.0f m");
      ImGui::SliderFloat("Relative humidity", &sky.relativeHumidity, 0.0F, 1.0F, "%.2f");
      ImGui::SliderFloat("Aerosol / pollution load", &sky.aerosolPollution, 0.0F, 1.0F, "%.2f");
      sky = render::sanitizeSkySettings(sky);
      ImGui::TextWrapped("Palette colors are sRGB and converted for HDR/ACES. Altitude reduces atmospheric density; humidity modifies aerosol haze rather than acting as a direct Rayleigh scatterer. Save the scene to persist these settings.");
    }
  };

  Entity* entity = scene.findEntity(selectedEntity_);
  if (!entity) {
    ImGui::TextDisabled("No object selected. Global render controls are still available below.");
    ImGui::Separator();
    renderGlobalSettings();
    ImGui::End();
    return;
  }

  const auto trackLastItem = [this, &scene](const SceneSnapshot& before, bool changed) {
    if (ImGui::IsItemActivated()) {
      inspectorBeforeSnapshot_ = before;
      inspectorEditActive_ = true;
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) {
      if (!inspectorEditActive_) inspectorBeforeSnapshot_ = before;
      recordCommand(scene, inspectorBeforeSnapshot_, "Inspector edit");
      inspectorEditActive_ = false;
    } else if (ImGui::IsItemDeactivated() && inspectorEditActive_) {
      inspectorEditActive_ = false;
    } else if (changed && !inspectorEditActive_ && !ImGui::IsItemActive()) {
      recordCommand(scene, before, "Inspector edit");
    }
  };

  std::array<char, 128> name{};
  const auto nameLength = (std::min)(entity->name.size(), name.size() - 1);
  std::memcpy(name.data(), entity->name.data(), nameLength);
  {
    const SceneSnapshot before = scene.snapshot();
    const bool changed = ImGui::InputText("Name", name.data(), name.size());
    if (changed) entity->name = name.data();
    trackLastItem(before, changed);
  }

  ImGui::TextDisabled("ID %llu | TYPE %s",
                      static_cast<unsigned long long>(entity->id), kindLabel(entity->kind));
  if (entity->parentId != 0) {
    const Entity* parent = scene.findEntity(entity->parentId);
    ImGui::TextDisabled("PARENT: %s", parent ? parent->name.c_str() : "Missing");
  } else {
    ImGui::TextDisabled("PARENT: ROOT");
  }

  {
    const SceneSnapshot before = scene.snapshot();
    const bool changed = ImGui::Checkbox("Visible", &entity->visible);
    trackLastItem(before, changed);
  }
  ImGui::Separator();
  ImGui::TextUnformatted("Transform");
  ImGui::TextDisabled(entity->parentId != 0 ? "LOCAL SPACE (relative to parent)" : "ROOT / WORLD SPACE");
  {
    const SceneSnapshot before = scene.snapshot();
    const bool changed = ImGui::DragFloat3("Position", glm::value_ptr(entity->transform.position), 0.05F);
    trackLastItem(before, changed);
  }
  {
    const SceneSnapshot before = scene.snapshot();
    const bool changed = ImGui::DragFloat3("Rotation", glm::value_ptr(entity->transform.rotation), 0.5F);
    trackLastItem(before, changed);
  }
  {
    const SceneSnapshot before = scene.snapshot();
    const bool changed = ImGui::DragFloat3("Scale", glm::value_ptr(entity->transform.scale),
                                           0.025F, 0.001F, 1000.0F);
    trackLastItem(before, changed);
  }

  ImGui::Separator();
  ImGui::TextUnformatted("Components");
  if (ImGui::Button("+ Add Component", {-1.0F, 25.0F})) {
    ImGui::OpenPopup("AddComponentPopup");
  }
  if (ImGui::BeginPopup("AddComponentPopup")) {
    if (!entity->meshRenderer && ImGui::MenuItem("Mesh Renderer")) {
      const SceneSnapshot before = scene.snapshot();
      entity->meshRenderer.emplace();
      recordCommand(scene, before, "Add Mesh Renderer component");
    }
    if (!entity->material && ImGui::MenuItem("Material")) {
      const SceneSnapshot before = scene.snapshot();
      entity->material.emplace();
      recordCommand(scene, before, "Add Material component");
    }
    if (!entity->camera && ImGui::MenuItem("Camera")) {
      const SceneSnapshot before = scene.snapshot();
      entity->camera.emplace();
      recordCommand(scene, before, "Add Camera component");
    }
    if (!entity->directionalLight && ImGui::MenuItem("Directional Light")) {
      const SceneSnapshot before = scene.snapshot();
      entity->directionalLight.emplace();
      recordCommand(scene, before, "Add Directional Light component");
    }
    if (!entity->pointLight && ImGui::MenuItem("Point Light")) {
      const SceneSnapshot before = scene.snapshot();
      entity->pointLight.emplace();
      recordCommand(scene, before, "Add Point Light component");
    }
    if (!entity->spotLight && ImGui::MenuItem("Spot Light")) {
      const SceneSnapshot before = scene.snapshot();
      entity->spotLight.emplace();
      recordCommand(scene, before, "Add Spot Light component");
    }
    if (!entity->rigidBody && ImGui::MenuItem("Rigid Body")) {
      const SceneSnapshot before = scene.snapshot();
      entity->rigidBody.emplace();
      recordCommand(scene, before, "Add Rigid Body component");
    }
    ImGui::EndPopup();
  }

  if (entity->meshRenderer) {
    if (ImGui::CollapsingHeader("Mesh Renderer", ImGuiTreeNodeFlags_DefaultOpen)) {
      ImGui::TextWrapped("Asset: %s", entity->meshRenderer->assetPath.empty()
        ? "Built-in primitive" : entity->meshRenderer->assetPath.c_str());
      if (entity->meshRenderer->geometry) {
        ImGui::Text("Vertices: %zu | Triangles: %zu",
          entity->meshRenderer->geometry->vertices.size(),
          entity->meshRenderer->geometry->indices.size() / 3U);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::ColorEdit3("Tint", glm::value_ptr(entity->meshRenderer->tint));
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::Checkbox("Cast Shadows", &entity->meshRenderer->castShadows);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::Checkbox("Receive Shadows", &entity->meshRenderer->receiveShadows);
        trackLastItem(before, changed);
      }
      if (ImGui::SmallButton("Remove Mesh Renderer")) {
        const SceneSnapshot before = scene.snapshot();
        entity->meshRenderer.reset();
        recordCommand(scene, before, "Remove Mesh Renderer component");
      }
    }
  }

  if (entity->material) {
    if (ImGui::CollapsingHeader("Material", ImGuiTreeNodeFlags_DefaultOpen)) {
      ImGui::TextDisabled("PER-MATERIAL SHADING MODEL");
      {
        static const char* shadingModels[]{"PBR", "TOON", "UNLIT"};
        const SceneSnapshot before = scene.snapshot();
        int selectedModel = static_cast<int>(entity->material->shadingModel);
        const bool changed = ImGui::Combo("Shading Model", &selectedModel,
                                          shadingModels, IM_ARRAYSIZE(shadingModels));
        if (changed && selectedModel >= 0 && selectedModel <= 2) {
          entity->material->shadingModel = static_cast<ShadingModel>(selectedModel);
        }
        trackLastItem(before, changed);
      }
      ImGui::Separator();
      ImGui::TextDisabled("METALLIC / ROUGHNESS PBR DATA");
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::ColorEdit4("Base Color",
          glm::value_ptr(entity->material->baseColor));
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::SliderFloat("Metallic",
          &entity->material->metallic, 0.0F, 1.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::SliderFloat("Roughness",
          &entity->material->roughness, 0.02F, 1.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::SliderFloat("Ambient Occlusion",
          &entity->material->ambientOcclusion, 0.0F, 1.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::ColorEdit3("Emissive Color",
          glm::value_ptr(entity->material->emissiveColor));
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::DragFloat("Emissive Strength",
          &entity->material->emissiveStrength, 0.025F, 0.0F, 100000.0F);
        trackLastItem(before, changed);
      }

      ImGui::Separator();
      ImGui::TextDisabled("LAYERED SURFACE / WEATHER RESPONSE");
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::SliderFloat("Clearcoat",
          &entity->material->clearcoat, 0.0F, 1.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::SliderFloat("Clearcoat Roughness",
          &entity->material->clearcoatRoughness, 0.04F, 1.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::SliderFloat("Wetness",
          &entity->material->wetness, 0.0F, 1.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::SliderFloat("Dust",
          &entity->material->dustAmount, 0.0F, 1.0F);
        trackLastItem(before, changed);
      }

      const auto editTexturePath = [this, &scene, &trackLastItem](const char* label, std::string& path) {
        std::array<char, 512> buffer{};
        const auto length = (std::min)(path.size(), buffer.size() - 1);
        std::memcpy(buffer.data(), path.data(), length);
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::InputText(label, buffer.data(), buffer.size());
        if (changed) path = buffer.data();
        trackLastItem(before, changed);
      };
      editTexturePath("Base Color Texture", entity->material->baseColorTexture);
      editTexturePath("Normal Texture", entity->material->normalTexture);
      editTexturePath("Metallic/Roughness Texture", entity->material->metallicRoughnessTexture);
      editTexturePath("Occlusion Texture", entity->material->occlusionTexture);
      editTexturePath("Emissive Texture", entity->material->emissiveTexture);

      ImGui::TextWrapped("Texture maps are loaded by the Vulkan renderer. Use paths relative to the project, executable folder, or Assets/Textures. PNG, JPEG, BMP and TIFF are decoded through Windows Imaging Component.");
      if (ImGui::SmallButton("Remove Material")) {
        const SceneSnapshot before = scene.snapshot();
        entity->material.reset();
        recordCommand(scene, before, "Remove Material component");
      }
    }
  }

  if (entity->camera) {
    if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::DragFloat("Field of View", &entity->camera->fieldOfView,
                                              0.25F, 10.0F, 120.0F, "%.1f deg");
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::DragFloat("Near Clip", &entity->camera->nearClip,
                                              0.01F, 0.001F, 100.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::DragFloat("Far Clip", &entity->camera->farClip,
                                              1.0F, 1.0F, 100000.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::Checkbox("Primary Camera", &entity->camera->primary);
        trackLastItem(before, changed);
      }
      if (ImGui::SmallButton("Remove Camera")) {
        const SceneSnapshot before = scene.snapshot();
        entity->camera.reset();
        recordCommand(scene, before, "Remove Camera component");
      }
    }
  }

  if (entity->directionalLight) {
    if (ImGui::CollapsingHeader("Directional Light", ImGuiTreeNodeFlags_DefaultOpen)) {
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::DragFloat3("Direction",
          glm::value_ptr(entity->directionalLight->direction), 0.01F, -1.0F, 1.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::ColorEdit3("Light Color",
          glm::value_ptr(entity->directionalLight->color));
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::DragFloat("Intensity",
          &entity->directionalLight->intensity, 0.025F, 0.0F, 100000.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::Checkbox("Light Cast Shadows",
          &entity->directionalLight->castShadows);
        trackLastItem(before, changed);
      }
      if (ImGui::SmallButton("Remove Directional Light")) {
        const SceneSnapshot before = scene.snapshot();
        entity->directionalLight.reset();
        recordCommand(scene, before, "Remove Directional Light component");
      }
    }
  }

  if (entity->pointLight) {
    if (ImGui::CollapsingHeader("Point Light", ImGuiTreeNodeFlags_DefaultOpen)) {
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::ColorEdit3("Point Light Color",
          glm::value_ptr(entity->pointLight->color));
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::DragFloat("Luminous Intensity",
          &entity->pointLight->intensity, 0.5F, 0.0F, 100000.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::DragFloat("Light Range",
          &entity->pointLight->range, 0.1F, 0.05F, 5000.0F, "%.2f m");
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::Checkbox("Cast Point Shadows",
          &entity->pointLight->castShadows);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::DragFloat("Shadow Bias",
          &entity->pointLight->shadowBias, 0.001F, 0.0F, 0.5F, "%.4f");
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::SliderFloat("Shadow Filter Radius",
          &entity->pointLight->shadowRadiusTexels, 0.0F, 8.0F, "%.2f texels");
        trackLastItem(before, changed);
      }
      {
        int samples = static_cast<int>(entity->pointLight->shadowSamples);
        const SceneSnapshot beforeSamples = scene.snapshot();
        const bool changed = ImGui::SliderInt("Shadow Samples", &samples, 4, 32);
        if (changed) entity->pointLight->shadowSamples = static_cast<std::uint32_t>(samples);
        trackLastItem(beforeSamples, changed);
      }
      if (ImGui::SmallButton("Remove Point Light")) {
        const SceneSnapshot before = scene.snapshot();
        entity->pointLight.reset();
        recordCommand(scene, before, "Remove Point Light component");
      }
    }
  }

  if (entity->spotLight) {
    if (ImGui::CollapsingHeader("Spot Light", ImGuiTreeNodeFlags_DefaultOpen)) {
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::ColorEdit3("Spot Light Color",
          glm::value_ptr(entity->spotLight->color));
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::DragFloat("Spot Luminous Intensity",
          &entity->spotLight->intensity, 0.5F, 0.0F, 100000.0F);
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::DragFloat("Spot Light Range",
          &entity->spotLight->range, 0.1F, 0.05F, 5000.0F, "%.2f m");
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const bool changed = ImGui::SliderFloat("Inner Cone",
          &entity->spotLight->innerConeDegrees, 0.5F, 89.0F, "%.1f deg");
        if (changed && entity->spotLight->outerConeDegrees <= entity->spotLight->innerConeDegrees) {
          entity->spotLight->outerConeDegrees =
            std::min(89.5F, entity->spotLight->innerConeDegrees + 0.5F);
        }
        trackLastItem(before, changed);
      }
      {
        const SceneSnapshot before = scene.snapshot();
        const float minimumOuter = std::min(89.5F, entity->spotLight->innerConeDegrees + 0.5F);
        const bool changed = ImGui::SliderFloat("Outer Cone",
          &entity->spotLight->outerConeDegrees, minimumOuter, 89.5F, "%.1f deg");
        trackLastItem(before, changed);
      }
      ImGui::TextWrapped("Direction follows the entity's local -Z axis. Rotate the entity to aim the cone.");
      if (ImGui::SmallButton("Remove Spot Light")) {
        const SceneSnapshot before = scene.snapshot();
        entity->spotLight.reset();
        recordCommand(scene, before, "Remove Spot Light component");
      }
    }
  }

  if (entity->rigidBody && ImGui::CollapsingHeader("Rigid Body", ImGuiTreeNodeFlags_DefaultOpen)) {
    {
      const SceneSnapshot before = scene.snapshot();
      const bool changed = ImGui::Checkbox("Dynamic", &entity->rigidBody->dynamic);
      trackLastItem(before, changed);
    }
    {
      const SceneSnapshot before = scene.snapshot();
      const bool changed = ImGui::DragFloat("Mass (kg)", &entity->rigidBody->mass, 0.05F, 0.001F, 100000.0F);
      trackLastItem(before, changed);
    }
    {
      const SceneSnapshot before = scene.snapshot();
      const bool changed = ImGui::DragFloat("Collision Radius", &entity->rigidBody->radius, 0.025F, 0.01F, 1000.0F);
      trackLastItem(before, changed);
    }
    {
      const SceneSnapshot before = scene.snapshot();
      const bool changed = ImGui::SliderFloat("Restitution", &entity->rigidBody->restitution, 0.0F, 1.0F);
      trackLastItem(before, changed);
    }
    {
      const SceneSnapshot before = scene.snapshot();
      const bool changed = ImGui::DragFloat3("Velocity", glm::value_ptr(entity->rigidBody->velocity), 0.05F);
      trackLastItem(before, changed);
    }
    ImGui::TextDisabled("Sphere collision + ground plane physics baseline");
    if (ImGui::SmallButton("Remove Rigid Body")) {
      const SceneSnapshot before = scene.snapshot();
      entity->rigidBody.reset();
      recordCommand(scene, before, "Remove Rigid Body component");
    }
  }

  renderGlobalSettings();

  ImGui::End();
}
bool EditorLayer::viewportInputAllowed() const {
  if (projectManagerOpen_ || !projectLoaded_) return false;
  // Camera input is evaluated before this frame's ImGui windows are rebuilt, so
  // use the last viewport rectangle with the current pointer position. Excluding
  // the title/toolbar strip prevents wheel zoom while clicking editor controls.
  const ImGuiIO& io = ImGui::GetIO();
  const float scaleX = std::max(io.DisplayFramebufferScale.x, 0.001F);
  const float scaleY = std::max(io.DisplayFramebufferScale.y, 0.001F);
  const float left = viewportRect_.x / scaleX;
  const float top = viewportRect_.y / scaleY;
  const float right = left + viewportRect_.z / scaleX;
  const float bottom = top + viewportRect_.w / scaleY;
  const ImVec2 mouse = io.MousePos;
  const bool inside = mouse.x >= left && mouse.x < right &&
                      mouse.y >= top + 64.0F && mouse.y < bottom;
  return inside && !io.WantTextInput && !ImGui::IsAnyItemActive();
}

void EditorLayer::renderViewport(Scene& scene, const Camera& camera,
                                 float x, float y, float width, float height) {
  ImGui::SetNextWindowPos({x, y}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize({width, height}, ImGuiCond_FirstUseEver);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, {0.0F, 0.0F, 0.0F, 0.0F});
  ImGui::Begin("Scene Viewport", nullptr,
               ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
               ImGuiWindowFlags_NoScrollWithMouse);

  viewportHovered_ = ImGui::IsWindowHovered();
  const ImVec2 viewportPosition = ImGui::GetWindowPos();
  const ImVec2 viewportSize = ImGui::GetWindowSize();
  const ImVec2 framebufferScale = ImGui::GetIO().DisplayFramebufferScale;
  viewportRect_ = {
    viewportPosition.x * framebufferScale.x,
    viewportPosition.y * framebufferScale.y,
    viewportSize.x * framebufferScale.x,
    viewportSize.y * framebufferScale.y
  };
  viewportAspect_ = viewportRect_.z / std::max(viewportRect_.w, 1.0F);

  ImDrawList* drawList = ImGui::GetWindowDrawList();
  drawList->PushClipRect(viewportPosition,
                         {viewportPosition.x + viewportSize.x,
                          viewportPosition.y + viewportSize.y}, true);
  drawList->AddText({viewportPosition.x + 12.0F, viewportPosition.y + 10.0F},
                    IM_COL32(210, 200, 235, 220), "SCENE VIEW | PERSPECTIVE");

  ImGui::SetCursorScreenPos({viewportPosition.x + 12.0F, viewportPosition.y + 34.0F});
  const auto modeButton = [this](const char* label, GizmoMode mode) {
    const bool active = gizmoMode_ == mode;
    if (active) ImGui::PushStyleColor(ImGuiCol_Button, {0.38F, 0.27F, 0.66F, 1.0F});
    const bool clicked = ImGui::Button(label, {66.0F, 25.0F});
    if (active) ImGui::PopStyleColor();
    if (clicked) {
      gizmoMode_ = mode;
      gizmoDragging_ = false;
      gizmoDragAxis_ = GizmoAxis::None;
      gizmoDragPlane_ = GizmoPlane::None;
    }
  };
  modeButton("MOVE", GizmoMode::Translate);
  ImGui::SameLine(0.0F, 4.0F);
  modeButton("ROTATE", GizmoMode::Rotate);
  ImGui::SameLine(0.0F, 4.0F);
  modeButton("SCALE", GizmoMode::Scale);
  ImGui::SameLine(0.0F, 9.0F);

  const char* spaceLabel = transformSpace_ == TransformSpace::World ? "WORLD" : "LOCAL";
  if (ImGui::Button(spaceLabel, {68.0F, 25.0F})) {
    transformSpace_ = transformSpace_ == TransformSpace::World
      ? TransformSpace::Local : TransformSpace::World;
    gizmoDragging_ = false;
  }
  ImGui::SameLine(0.0F, 8.0F);
  ImGui::Checkbox("SNAP", &snapEnabled_);
  if (snapEnabled_) {
    ImGui::SameLine(0.0F, 5.0F);
    ImGui::SetNextItemWidth(64.0F);
    if (gizmoMode_ == GizmoMode::Translate) {
      ImGui::DragFloat("##MoveSnap", &moveSnapStep_, 0.025F, 0.01F, 100.0F, "%.2f");
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Movement snap step");
    } else if (gizmoMode_ == GizmoMode::Rotate) {
      ImGui::DragFloat("##RotateSnap", &rotationSnapStep_, 0.5F, 1.0F, 90.0F, "%.1f deg");
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Rotation snap in degrees");
    } else {
      ImGui::DragFloat("##ScaleSnap", &scaleSnapStep_, 0.01F, 0.01F, 10.0F, "%.2f");
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Scale snap step");
    }
  }

  const glm::mat4 viewProjection = camera.viewProjection(viewportAspect_);
  Entity* selected = scene.findEntity(selectedEntity_);
  const ImVec2 mouse = ImGui::GetIO().MousePos;

  if (gizmoDragging_ && selected && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    const int axisIndex = gizmoDragAxis_ == GizmoAxis::X ? 0 :
                          gizmoDragAxis_ == GizmoAxis::Y ? 1 : 2;

    if (gizmoMode_ == GizmoMode::Rotate) {
      const glm::vec2 offset{mouse.x - gizmoCenterScreen_.x,
                             mouse.y - gizmoCenterScreen_.y};
      const float angle = std::atan2(offset.y, offset.x);
      float deltaAngle = angle - gizmoStartAngle_;
      while (deltaAngle > kPi) deltaAngle -= 2.0F * kPi;
      while (deltaAngle < -kPi) deltaAngle += 2.0F * kPi;
      float deltaDegrees = glm::degrees(deltaAngle);
      if (snapEnabled_) {
        deltaDegrees = std::round(deltaDegrees / rotationSnapStep_) * rotationSnapStep_;
      }
      selected->transform.rotation[axisIndex] = gizmoStartRotation_[axisIndex] + deltaDegrees;
      preserveGeometryPivot(scene, *selected, gizmoLocalCenter_, gizmoStartWorldPosition_);
    } else if (gizmoDragPlane_ != GizmoPlane::None) {
      glm::vec3 currentHit{0.0F};
      if (intersectMouseRayPlane(camera, viewportAspect_, mouse, viewportPosition,
                                 viewportSize, gizmoStartWorldPosition_, gizmoPlaneNormal_,
                                 currentHit)) {
        const glm::vec3 movement = currentHit - gizmoStartPlaneHit_;
        float deltaA = glm::dot(movement, gizmoWorldAxis_);
        float deltaB = glm::dot(movement, gizmoWorldAxisB_);
        if (gizmoMode_ == GizmoMode::Translate) {
          if (snapEnabled_) {
            deltaA = std::round(deltaA / moveSnapStep_) * moveSnapStep_;
            deltaB = std::round(deltaB / moveSnapStep_) * moveSnapStep_;
          }
          selected->transform.position =
            gizmoStartPosition_ + worldDeltaToParentLocal(scene, *selected, gizmoWorldAxis_ * deltaA + gizmoWorldAxisB_ * deltaB);
        } else {
          float scaleA = deltaA * 0.75F;
          float scaleB = deltaB * 0.75F;
          if (snapEnabled_) {
            scaleA = std::round(scaleA / scaleSnapStep_) * scaleSnapStep_;
            scaleB = std::round(scaleB / scaleSnapStep_) * scaleSnapStep_;
          }
          selected->transform.scale[gizmoPlaneAxisA_] =
            std::max(0.001F, gizmoStartScale_[gizmoPlaneAxisA_] + scaleA);
          selected->transform.scale[gizmoPlaneAxisB_] =
            std::max(0.001F, gizmoStartScale_[gizmoPlaneAxisB_] + scaleB);
          preserveGeometryPivot(scene, *selected, gizmoLocalCenter_, gizmoStartWorldPosition_);
        }
      }
    } else {
      const glm::vec2 delta{mouse.x - gizmoStartMouse_.x, mouse.y - gizmoStartMouse_.y};
      const float projectedPixels = glm::dot(delta, gizmoScreenAxis_);
      float worldDelta =
        (projectedPixels / std::max(gizmoScreenLength_, 1.0F)) * gizmoWorldLength_;

      if (gizmoMode_ == GizmoMode::Translate) {
        if (snapEnabled_) worldDelta = std::round(worldDelta / moveSnapStep_) * moveSnapStep_;
        selected->transform.position = gizmoStartPosition_ + worldDeltaToParentLocal(scene, *selected, gizmoWorldAxis_ * worldDelta);
      } else {
        float scaleDelta = worldDelta * 0.75F;
        if (snapEnabled_) scaleDelta = std::round(scaleDelta / scaleSnapStep_) * scaleSnapStep_;
        selected->transform.scale[axisIndex] =
          std::max(0.001F, gizmoStartScale_[axisIndex] + scaleDelta);
        preserveGeometryPivot(scene, *selected, gizmoLocalCenter_, gizmoStartWorldPosition_);
      }
    }
  }

  if (gizmoDragging_ && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
    if (Entity* edited = scene.findEntity(gizmoStartEntityId_)) {
      const bool changed =
        glm::length(edited->transform.position - gizmoStartPosition_) > 0.0001F ||
        glm::length(edited->transform.rotation - gizmoStartRotation_) > 0.0001F ||
        glm::length(edited->transform.scale - gizmoStartScale_) > 0.0001F;
      if (changed) recordCommand(scene, gizmoBeforeSnapshot_, "Transform gizmo");
    }
    gizmoDragging_ = false;
    gizmoDragAxis_ = GizmoAxis::None;
    gizmoDragPlane_ = GizmoPlane::None;
    gizmoStartEntityId_ = 0;
  }

  ImVec2 gizmoCenter{0.0F, 0.0F};
  std::array<GizmoAxisVisual, 3> axisVisuals{};
  std::array<std::vector<ImVec2>, 3> rotationRings{};
  struct PlaneVisual {
    GizmoPlane plane{GizmoPlane::None};
    int axisA{0};
    int axisB{1};
    std::array<ImVec2, 4> points{};
    bool visible{false};
  };
  std::array<PlaneVisual, 3> planeVisuals{};
  float gizmoWorldLength = 1.0F;
  glm::vec3 selectedLocalCenter{0.0F};
  if (selected && selected->meshRenderer && selected->meshRenderer->geometry) {
    const auto& geometry = *selected->meshRenderer->geometry;
    selectedLocalCenter = (geometry.boundsMin + geometry.boundsMax) * 0.5F;
  }
  const glm::vec3 gizmoWorldPosition = selected
    ? glm::vec3(scene.worldMatrix(selected->id) * glm::vec4(selectedLocalCenter, 1.0F))
    : glm::vec3(0.0F);
  const bool hasGizmo = selected && selected->meshRenderer && selected->visible &&
    projectToScreen(viewProjection, gizmoWorldPosition,
                    viewportPosition, viewportSize, gizmoCenter);

  if (hasGizmo) {
    const float cameraDistance = glm::length(camera.position() - gizmoWorldPosition);
    gizmoWorldLength = std::clamp(cameraDistance * 0.16F, 0.65F, 8.0F);
    gizmoWorldLength_ = gizmoWorldLength;
    gizmoCenterScreen_ = {gizmoCenter.x, gizmoCenter.y};

    const glm::mat3 worldBasis(scene.worldMatrix(selected->id));
    std::array<glm::vec3, 3> worldAxes{};
    for (int axis = 0; axis < 3; ++axis) {
      worldAxes[static_cast<std::size_t>(axis)] = transformSpace_ == TransformSpace::Local
        ? glm::normalize(worldBasis[axis]) : axisVector(axis);
    }

    // The selected bounds are drawn from the actual imported mesh bounds when available.
    const glm::vec3 boundsMin = selected->meshRenderer && selected->meshRenderer->geometry ? selected->meshRenderer->geometry->boundsMin : glm::vec3(-1.0F);
    const glm::vec3 boundsMax = selected->meshRenderer && selected->meshRenderer->geometry ? selected->meshRenderer->geometry->boundsMax : glm::vec3(1.0F);
    const glm::mat4 model = scene.worldMatrix(selected->id);
    std::array<glm::vec3, 8> worldCorners{};
    for (int corner = 0; corner < 8; ++corner) {
      const glm::vec3 local{
        (corner & 1) ? boundsMax.x : boundsMin.x,
        (corner & 2) ? boundsMax.y : boundsMin.y,
        (corner & 4) ? boundsMax.z : boundsMin.z
      };
      worldCorners[static_cast<std::size_t>(corner)] =
        glm::vec3(model * glm::vec4(local, 1.0F));
    }
    constexpr std::array<std::array<int, 2>, 12> edges{{
      {{0,1}},{{0,2}},{{0,4}},{{1,3}},{{1,5}},{{2,3}},
      {{2,6}},{{3,7}},{{4,5}},{{4,6}},{{5,7}},{{6,7}}
    }};
    for (const auto& edge : edges) {
      ImVec2 clippedA{}, clippedB{};
      if (projectClippedSegment(viewProjection,
            worldCorners[static_cast<std::size_t>(edge[0])],
            worldCorners[static_cast<std::size_t>(edge[1])],
            viewportPosition, viewportSize, clippedA, clippedB)) {
        drawList->AddLine(clippedA, clippedB, IM_COL32(245, 225, 130, 230), 2.0F);
      }
    }

    for (int axisIndex = 0; axisIndex < 3; ++axisIndex) {
      auto& visual = axisVisuals[static_cast<std::size_t>(axisIndex)];
      visual.worldAxis = worldAxes[static_cast<std::size_t>(axisIndex)];

      if (gizmoMode_ == GizmoMode::Rotate) {
        glm::vec3 reference = std::abs(visual.worldAxis.y) < 0.85F
          ? glm::vec3(0.0F, 1.0F, 0.0F) : glm::vec3(1.0F, 0.0F, 0.0F);
        const glm::vec3 basisA = glm::normalize(glm::cross(visual.worldAxis, reference));
        const glm::vec3 basisB = glm::normalize(glm::cross(visual.worldAxis, basisA));
        auto& ring = rotationRings[static_cast<std::size_t>(axisIndex)];
        ring.reserve(65);
        for (int step = 0; step <= 64; ++step) {
          const float angle = (static_cast<float>(step) / 64.0F) * 2.0F * kPi;
          const glm::vec3 world = gizmoWorldPosition +
            (basisA * std::cos(angle) + basisB * std::sin(angle)) * (gizmoWorldLength * 0.88F);
          ImVec2 projected{};
          if (projectToScreen(viewProjection, world, viewportPosition, viewportSize, projected)) {
            ring.push_back(projected);
          }
        }
        for (std::size_t point = 1; point < ring.size(); ++point) {
          drawList->AddLine(ring[point - 1], ring[point], axisColor(axisIndex, false), 2.5F);
        }
      } else {
        const glm::vec3 endpoint = gizmoWorldPosition +
                                  visual.worldAxis * gizmoWorldLength;
        if (projectToScreen(viewProjection, endpoint, viewportPosition, viewportSize, visual.end)) {
          const ImVec2 startPoint = gizmoCenter;
          const ImVec2 difference{visual.end.x - startPoint.x, visual.end.y - startPoint.y};
          visual.pixelLength = std::sqrt(difference.x * difference.x +
                                         difference.y * difference.y);
          if (visual.pixelLength > 1.0F) {
            visual.screenDirection = {
              difference.x / visual.pixelLength,
              difference.y / visual.pixelLength
            };
          }
          drawList->AddLine(startPoint, visual.end, axisColor(axisIndex, false), 3.5F);
          const ImVec2 perpendicular{-visual.screenDirection.y, visual.screenDirection.x};
          if (gizmoMode_ == GizmoMode::Translate) {
            const ImVec2 base{visual.end.x - visual.screenDirection.x * 12.0F,
                              visual.end.y - visual.screenDirection.y * 12.0F};
            const ImVec2 wingA{base.x + perpendicular.x * 5.5F,
                               base.y + perpendicular.y * 5.5F};
            const ImVec2 wingB{base.x - perpendicular.x * 5.5F,
                               base.y - perpendicular.y * 5.5F};
            drawList->AddTriangleFilled(visual.end, wingA, wingB, axisColor(axisIndex, false));
          } else {
            drawList->AddRectFilled({visual.end.x - 5.0F, visual.end.y - 5.0F},
                                    {visual.end.x + 5.0F, visual.end.y + 5.0F},
                                    axisColor(axisIndex, false), 2.0F);
          }
          const char* label = axisIndex == 0 ? "X" : axisIndex == 1 ? "Y" : "Z";
          drawList->AddText({visual.end.x + 6.0F, visual.end.y - 8.0F},
                            axisColor(axisIndex, false), label);
        }
      }
    }

    // Translate and scale tools expose small plane handles between each axis pair.
    if (gizmoMode_ != GizmoMode::Rotate) {
      constexpr std::array<std::array<int, 2>, 3> planeAxes{{
        {{0, 1}}, {{0, 2}}, {{1, 2}}
      }};
      constexpr std::array<GizmoPlane, 3> planeIds{
        GizmoPlane::XY, GizmoPlane::XZ, GizmoPlane::YZ
      };
      constexpr std::array<ImU32, 3> planeColors{
        IM_COL32(220, 180, 105, 115),
        IM_COL32(120, 190, 235, 115),
        IM_COL32(180, 145, 235, 115)
      };

      for (std::size_t index = 0; index < planeVisuals.size(); ++index) {
        auto& visual = planeVisuals[index];
        visual.plane = planeIds[index];
        visual.axisA = planeAxes[index][0];
        visual.axisB = planeAxes[index][1];
        const glm::vec3 axisA = worldAxes[static_cast<std::size_t>(visual.axisA)];
        const glm::vec3 axisB = worldAxes[static_cast<std::size_t>(visual.axisB)];
        const float inner = gizmoWorldLength * 0.23F;
        const float outer = gizmoWorldLength * 0.42F;
        const std::array<glm::vec3, 4> points{{
          gizmoWorldPosition + axisA * inner + axisB * inner,
          gizmoWorldPosition + axisA * outer + axisB * inner,
          gizmoWorldPosition + axisA * outer + axisB * outer,
          gizmoWorldPosition + axisA * inner + axisB * outer
        }};
        bool allProjected = true;
        for (std::size_t point = 0; point < points.size(); ++point) {
          allProjected = allProjected && projectToScreen(
            viewProjection, points[point], viewportPosition, viewportSize, visual.points[point]);
        }
        visual.visible = allProjected;
        if (allProjected) {
          drawList->AddConvexPolyFilled(visual.points.data(), 4, planeColors[index]);
          drawList->AddPolyline(visual.points.data(), 4, IM_COL32(238, 228, 255, 190),
                                ImDrawFlags_Closed, 1.5F);
        }
      }
    }
    drawList->AddCircleFilled(gizmoCenter, 5.0F, IM_COL32(245, 245, 255, 255));
  }

  if (viewportHovered_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
      !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive()) {
    GizmoAxis hitAxis = GizmoAxis::None;
    GizmoPlane hitPlane = GizmoPlane::None;
    int hitPlaneAxisA = 0;
    int hitPlaneAxisB = 1;
    float nearestAxisDistance = 10.0F;
    float hitT = 0.0F;

    if (hasGizmo && gizmoMode_ != GizmoMode::Rotate) {
      // Plane handles are tested first so their near-origin area wins over the axis stems.
      for (const auto& plane : planeVisuals) {
        if (plane.visible && pointInQuad(mouse, plane.points)) {
          hitPlane = plane.plane;
          hitPlaneAxisA = plane.axisA;
          hitPlaneAxisB = plane.axisB;
          break;
        }
      }
      for (int axisIndex = 0; axisIndex < 3; ++axisIndex) {
        const auto& visual = axisVisuals[static_cast<std::size_t>(axisIndex)];
        if (visual.pixelLength <= 1.0F) continue;
        const float distance = distanceToSegment(mouse, gizmoCenter, visual.end, &hitT);
        if (distance < nearestAxisDistance && hitT > 0.10F && hitPlane == GizmoPlane::None) {
          nearestAxisDistance = distance;
          hitAxis = axisIndex == 0 ? GizmoAxis::X :
                    axisIndex == 1 ? GizmoAxis::Y : GizmoAxis::Z;
        }
      }
    } else if (hasGizmo) {
      for (int axisIndex = 0; axisIndex < 3; ++axisIndex) {
        const auto& ring = rotationRings[static_cast<std::size_t>(axisIndex)];
        for (std::size_t point = 1; point < ring.size(); ++point) {
          const float distance = distanceToSegment(mouse, ring[point - 1], ring[point]);
          if (distance < nearestAxisDistance) {
            nearestAxisDistance = distance;
            hitAxis = axisIndex == 0 ? GizmoAxis::X :
                      axisIndex == 1 ? GizmoAxis::Y : GizmoAxis::Z;
          }
        }
      }
    }

    if ((hitAxis != GizmoAxis::None || hitPlane != GizmoPlane::None) && selected) {
      gizmoDragAxis_ = hitAxis;
      gizmoDragPlane_ = hitPlane;
      gizmoDragging_ = true;
      gizmoStartEntityId_ = selected->id;
      gizmoBeforeSnapshot_ = scene.snapshot();
      gizmoStartMouse_ = {mouse.x, mouse.y};
      gizmoStartPosition_ = selected->transform.position;
      gizmoLocalCenter_ = selectedLocalCenter;
      gizmoStartWorldPosition_ = gizmoWorldPosition;
      gizmoStartRotation_ = selected->transform.rotation;
      gizmoStartScale_ = selected->transform.scale;

      const glm::mat3 worldBasis(scene.worldMatrix(selected->id));
      const std::array<glm::vec3, 3> worldAxes{{
        transformSpace_ == TransformSpace::Local ? glm::normalize(worldBasis[0]) : axisVector(0),
        transformSpace_ == TransformSpace::Local ? glm::normalize(worldBasis[1]) : axisVector(1),
        transformSpace_ == TransformSpace::Local ? glm::normalize(worldBasis[2]) : axisVector(2)
      }};

      if (hitPlane != GizmoPlane::None) {
        gizmoPlaneAxisA_ = hitPlaneAxisA;
        gizmoPlaneAxisB_ = hitPlaneAxisB;
        gizmoWorldAxis_ = worldAxes[static_cast<std::size_t>(hitPlaneAxisA)];
        gizmoWorldAxisB_ = worldAxes[static_cast<std::size_t>(hitPlaneAxisB)];
        gizmoPlaneNormal_ = glm::normalize(glm::cross(gizmoWorldAxis_, gizmoWorldAxisB_));
        if (!intersectMouseRayPlane(camera, viewportAspect_, mouse, viewportPosition,
                                    viewportSize, gizmoWorldPosition,
                                    gizmoPlaneNormal_, gizmoStartPlaneHit_)) {
          gizmoDragging_ = false;
          gizmoDragPlane_ = GizmoPlane::None;
        }
      } else {
        const int axisIndex = hitAxis == GizmoAxis::X ? 0 : hitAxis == GizmoAxis::Y ? 1 : 2;
        gizmoWorldAxis_ = worldAxes[static_cast<std::size_t>(axisIndex)];
        if (gizmoMode_ != GizmoMode::Rotate) {
          const auto& visual = axisVisuals[static_cast<std::size_t>(axisIndex)];
          gizmoScreenAxis_ = visual.screenDirection;
          gizmoScreenLength_ = visual.pixelLength;
        } else {
          const glm::vec2 offset{mouse.x - gizmoCenter.x, mouse.y - gizmoCenter.y};
          gizmoStartAngle_ = std::atan2(offset.y, offset.x);
        }
      }
    } else {
      selectedEntity_ = pickEntity(scene, camera, viewportAspect_, mouse,
                                   viewportPosition, viewportSize);
      selectionInitialized_ = true;
      gizmoDragging_ = false;
      gizmoDragAxis_ = GizmoAxis::None;
      gizmoDragPlane_ = GizmoPlane::None;
    }
  }

  if (hasGizmo) {
    const char* modeLabel = gizmoMode_ == GizmoMode::Translate ? "MOVE" :
                            gizmoMode_ == GizmoMode::Rotate ? "ROTATE" : "SCALE";
    const char* spaceLabelText = transformSpace_ == TransformSpace::World ? "WORLD SPACE" : "LOCAL SPACE";
    drawList->AddText({viewportPosition.x + 12.0F, viewportPosition.y + 68.0F},
                      IM_COL32(195, 185, 220, 210), modeLabel);
    drawList->AddText({viewportPosition.x + 92.0F, viewportPosition.y + 68.0F},
                      IM_COL32(165, 155, 195, 205), spaceLabelText);
  } else {
    drawList->AddText({viewportPosition.x + 12.0F, viewportPosition.y + 68.0F},
                      IM_COL32(170, 175, 190, 190), "Click a mesh to select it");
  }

  drawList->AddText({viewportPosition.x + 12.0F, viewportPosition.y + viewportSize.y - 25.0F},
                    IM_COL32(195, 185, 220, 215),
                    "WASD FLY | E/Q UP-DOWN | RMB LOOK | MMB ORBIT | SHIFT+MMB PAN | SHIFT BOOST | CTRL PRECISE | F FOCUS | WHEEL ZOOM");

  viewportHovered_ = ImGui::IsWindowHovered() &&
    !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive();
  drawList->PopClipRect();
  ImGui::End();
  ImGui::PopStyleColor();
}
void EditorLayer::renderContentBrowser(Scene& scene, float x, float y, float width, float height) {
  static const char* tabs[]{"TEXTURES", "MODELS", "SCRIPTS", "PRESETS", "ENVIRONMENT"};
  static const char* folders[]{"Textures", "Models", "Scripts", "Presets", "Environment"};
  ImGui::SetNextWindowPos({x, y});
  ImGui::SetNextWindowSize({width, height});
  ImGui::Begin("Content Browser", nullptr, Panel);

  if (ImGui::BeginTabBar("Asset Categories")) {
    for (int index = 0; index < 4; ++index) {
      if (ImGui::BeginTabItem(tabs[index])) {
        activeAssetTab_ = index;
        ImGui::EndTabItem();
      }
    }
    ImGui::EndTabBar();
  }

  const auto projectAssets = activeProjectPath_.empty()
    ? std::filesystem::path("Assets")
    : activeProjectPath_ / "Assets";
  const auto folder = projectAssets / folders[activeAssetTab_];

  const auto& assetDatabase = assetProjectManager_.database();
  const auto& assetDatabaseChanges = assetProjectManager_.changes();

  if (!activeProjectPath_.empty()) {
    if (ImGui::Button("SCAN ASSET DATABASE", {178.0F, 27.0F})) {
      assetProjectManager_.requestScan();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s | %s | PENDING EVENTS: %zu",
      assetProjectManager_.isWatching() ? "WATCHING" : "WATCHER OFF",
      assetProjectManager_.isScanning() ? "SCANNING" : "IDLE",
      assetProjectManager_.pendingFileEvents());
    if (!assetProjectManager_.watcherError().empty()) {
      ImGui::TextColored({1.0F, 0.62F, 0.32F, 1.0F},
        "File watcher: %s", assetProjectManager_.watcherError().c_str());
    }
    if (!assetProjectManager_.statusMessage().empty()) {
      ImGui::TextDisabled("%s", assetProjectManager_.statusMessage().c_str());
    }

    ImGui::TextDisabled("INDEXED: %zu  |  CHANGES: %zu  |  DEPENDENCIES: %zu  |  WARNINGS: %zu",
                        assetDatabase.entries().size(), assetDatabaseChanges.size(),
                        assetDatabase.dependencies().size(),
                        assetDatabase.dependencyIssues().size());

    if (!assetDatabaseChanges.empty()) {
      if (ImGui::BeginChild("AssetDatabaseChanges", {0.0F, 88.0F}, true)) {
        const std::size_t visibleCount = std::min<std::size_t>(
          assetDatabaseChanges.size(), 8U);
        for (std::size_t index = 0; index < visibleCount; ++index) {
          const auto& change = assetDatabaseChanges[index];
          const char* kind = "MODIFIED";
          if (change.kind == AssetDatabaseChangeKind::Added) kind = "ADDED";
          else if (change.kind == AssetDatabaseChangeKind::Removed) kind = "REMOVED";
          else if (change.kind == AssetDatabaseChangeKind::Moved) kind = "MOVED";
          const auto relative = change.relativePath.generic_string();
          if (change.kind == AssetDatabaseChangeKind::Moved) {
            const auto previous = change.previousPath.generic_string();
            ImGui::Text("%-8s  %s  <-  %s", kind, relative.c_str(), previous.c_str());
          } else {
            ImGui::Text("%-8s  %s", kind, relative.c_str());
          }
        }
        if (assetDatabaseChanges.size() > visibleCount) {
          ImGui::TextDisabled("... and %zu more changes",
            assetDatabaseChanges.size() - visibleCount);
        }
      }
      ImGui::EndChild();
    }

    if (!assetProjectManager_.affectedModelPaths().empty()) {
      if (ImGui::BeginChild("AssetDatabaseReimportCandidates", {0.0F, 68.0F}, true)) {
        ImGui::TextDisabled("MODELS AFFECTED BY CHANGES (REIMPORT REVIEW)");
        const auto& affected = assetProjectManager_.affectedModelPaths();
        const std::size_t visibleCount = std::min<std::size_t>(affected.size(), 4U);
        for (std::size_t index = 0; index < visibleCount; ++index) {
          const auto pathText = affected[index].generic_string();
          ImGui::Text("MODEL  %s", pathText.c_str());
        }
        if (affected.size() > visibleCount) {
          ImGui::TextDisabled("... and %zu more affected models",
            affected.size() - visibleCount);
        }
      }
      ImGui::EndChild();
    }

    if (!assetDatabase.dependencyIssues().empty()) {
      if (ImGui::BeginChild("AssetDatabaseDependencyWarnings", {0.0F, 72.0F}, true)) {
        const std::size_t visibleCount = std::min<std::size_t>(
          assetDatabase.dependencyIssues().size(), 4U);
        for (std::size_t index = 0; index < visibleCount; ++index) {
          const auto& issue = assetDatabase.dependencyIssues()[index];
          const auto pathText = issue.assetPath.generic_string();
          ImGui::TextColored({1.0F, 0.62F, 0.32F, 1.0F}, "%s", pathText.c_str());
          ImGui::TextWrapped("%s", issue.message.c_str());
        }
        if (assetDatabase.dependencyIssues().size() > visibleCount) {
          ImGui::TextDisabled("... and %zu more dependency warnings",
            assetDatabase.dependencyIssues().size() - visibleCount);
        }
      }
      ImGui::EndChild();
    }
    ImGui::Separator();
  }

  if (activeAssetTab_ == 4) {
    if (ImGui::Button("IMPORT HDR", {112.0F, 27.0F})) {
      const auto selectedFile = chooseEnvironmentHdrFile();
      if (selectedFile) {
        try {
          std::filesystem::create_directories(folder);
          const auto destination = folder / "default.hdr";
          std::error_code compareError;
          const auto sourcePath = std::filesystem::weakly_canonical(*selectedFile, compareError);
          compareError.clear();
          const auto destinationPath = std::filesystem::weakly_canonical(destination, compareError);
          if (compareError || sourcePath != destinationPath) {
            std::filesystem::copy_file(*selectedFile, destination,
              std::filesystem::copy_options::overwrite_existing);
          }
          statusMessage_ = "HDR environment selected. IBL will rebuild on the next rendered frame.";
        } catch (const std::exception& exception) {
          statusMessage_ = "HDR import failed: " + std::string(exception.what());
        }
      }
    }
    ImGui::SameLine();
  }
  if (activeAssetTab_ == 1) {
    if (ImGui::Button("IMPORT 3D MODEL...", {150.0F, 27.0F})) {
      const auto selectedFile = chooseModelFile();
      if (selectedFile) {
        pendingModelFile_ = *selectedFile;
        pendingAssetRoot_ = selectedFile->parent_path();
        pendingDependencyReport_ = {};
        AssetDependencyResolver resolver;
        pendingDependenciesReady_ = resolver.resolve(
          pendingModelFile_, pendingAssetRoot_, pendingDependencyReport_,
          &pendingDependencyError_);
        dependencyPreviewOpen_ = true;
        ImGui::OpenPopup("Package Model Dependencies");
      }
    }
    ImGui::SameLine();
  }
  if (dependencyPreviewOpen_ &&
      ImGui::BeginPopupModal("Package Model Dependencies", &dependencyPreviewOpen_,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextWrapped("RAGE will collect this model and its referenced local files into the project.");
    ImGui::Separator();
    ImGui::Text("MODEL: %s", pendingModelFile_.filename().string().c_str());
    ImGui::TextWrapped("SOURCE ROOT: %s", pendingAssetRoot_.string().c_str());

    if (!pendingDependenciesReady_) {
      ImGui::Spacing();
      ImGui::TextColored({1.0F, 0.48F, 0.32F, 1.0F}, "DEPENDENCIES COULD NOT BE RESOLVED");
      ImGui::TextWrapped("%s", pendingDependencyError_.c_str());
    } else {
      ImGui::Text("DEPENDENCIES FOUND: %zu",
                  pendingDependencyReport_.dependencies.size());
      if (ImGui::BeginChild("ModelDependencyPreview", {590.0F, 210.0F}, true)) {
        for (const auto& dependency : pendingDependencyReport_.dependencies) {
          std::error_code sizeError;
          const auto bytes = std::filesystem::file_size(dependency.sourcePath, sizeError);
          const auto relative = dependency.relativePath.generic_string();
          if (!sizeError) {
            ImGui::Text("%-9s  %s  (%.2f KB)", dependencyKindLabel(dependency.kind),
                        relative.c_str(), static_cast<double>(bytes) / 1024.0);
          } else {
            ImGui::Text("%-9s  %s", dependencyKindLabel(dependency.kind), relative.c_str());
          }
        }
      }
      ImGui::EndChild();
    }

    ImGui::Spacing();
    if (ImGui::Button("CHANGE SOURCE ROOT...", {190.0F, 28.0F})) {
      const auto newRoot = chooseAssetDependencyRootFolder();
      if (newRoot) {
        pendingAssetRoot_ = *newRoot;
        AssetDependencyResolver resolver;
        pendingDependenciesReady_ = resolver.resolve(
          pendingModelFile_, pendingAssetRoot_, pendingDependencyReport_,
          &pendingDependencyError_);
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("CANCEL", {100.0F, 28.0F})) {
      pendingModelFile_.clear();
      pendingAssetRoot_.clear();
      pendingDependencyReport_ = {};
      pendingDependencyError_.clear();
      pendingDependenciesReady_ = false;
      dependencyPreviewOpen_ = false;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!pendingDependenciesReady_);
    if (ImGui::Button("PACKAGE + IMPORT", {170.0F, 28.0F})) {
      try {
        std::string folderName = pendingModelFile_.stem().string();
        for (char& value : folderName) {
          const unsigned char character = static_cast<unsigned char>(value);
          if (!(std::isalnum(character) || value == '_' || value == '-' || value == ' '))
            value = '_';
        }
        if (folderName.empty() || folderName == "." || folderName == "..")
          folderName = "ImportedModel";

        auto packageName = folderName;
        std::filesystem::path relativeDestination = std::filesystem::path("Models") / packageName;
        unsigned int suffix = 1;
        while (std::filesystem::exists(projectAssets / relativeDestination)) {
          packageName = folderName + "_" + std::to_string(suffix++);
          relativeDestination = std::filesystem::path("Models") / packageName;
        }

        AssetDependencyResolver resolver;
        CookedAssetPackage package;
        AssetDependencyReport packagedReport;
        std::string packageError;
        if (!resolver.cookModel(pendingModelFile_, pendingAssetRoot_, projectAssets,
                                relativeDestination, package, &packagedReport,
                                &packageError)) {
          throw std::runtime_error(packageError.empty()
            ? "Could not create the portable model package." : packageError);
        }

        AssetPackageValidationReport validationReport;
        AssetCooker packageCooker;
        if (!packageCooker.inspectPackage(package.destinationRoot, validationReport,
                                          &packageError)) {
          const std::string details =
            " (missing: " + std::to_string(validationReport.missingFiles.size()) +
            ", modified: " + std::to_string(validationReport.modifiedFiles.size()) +
            ", unlisted: " + std::to_string(validationReport.unlistedFiles.size()) +
            ", manifest/errors: " + std::to_string(validationReport.errors.size()) + ")";
          std::error_code cleanupError;
          std::filesystem::remove_all(package.destinationRoot, cleanupError);
          throw std::runtime_error(
            "The staged portable model package failed validation: " +
            (packageError.empty() ? std::string("unknown package validation error")
                                  : packageError) + details);
        }

        const auto modelRelative = packagedReport.modelPath.lexically_relative(
          packagedReport.assetRoot);
        if (modelRelative.empty() || *modelRelative.begin() == "..") {
          std::filesystem::remove_all(package.destinationRoot);
          throw std::runtime_error("Resolved model path is outside the package root.");
        }
        const auto packagedModel = package.destinationRoot / modelRelative;
        const SceneSnapshot before = scene.snapshot();
        const std::size_t firstImportedEntity = scene.entities().size();
        std::string importError;
        if (!scene.importModel(packagedModel, &importError)) {
          std::filesystem::remove_all(package.destinationRoot);
          throw std::runtime_error(importError.empty()
            ? "The packaged model could not be imported into the scene." : importError);
        }

        selectedEntity_ = 0;
        for (std::size_t index = firstImportedEntity; index < scene.entities().size(); ++index) {
          const auto& entity = scene.entities()[index];
          if (entity.meshRenderer) selectedEntity_ = entity.id;
        }
        recordCommand(scene, before, "Import packaged 3D model");
        statusMessage_ = "Imported and validated " + pendingModelFile_.filename().string() +
          " with " + std::to_string(package.files.size()) +
          " packaged files. Portable assets: " +
          (package.destinationRoot.lexically_relative(projectAssets)).generic_string();

        pendingModelFile_.clear();
        pendingAssetRoot_.clear();
        pendingDependencyReport_ = {};
        pendingDependencyError_.clear();
        pendingDependenciesReady_ = false;
        dependencyPreviewOpen_ = false;
        ImGui::CloseCurrentPopup();
      } catch (const std::exception& exception) {
        pendingDependencyError_ = exception.what();
        statusMessage_ = "Portable model import failed: " + pendingDependencyError_;
      }
    }
    ImGui::EndDisabled();
    ImGui::EndPopup();
  }

  if (ImGui::Button("ADD", {82.0F, 27.0F})) {
    try {
      std::filesystem::create_directories(folder);
      const std::string command =
        "explorer \"" + std::filesystem::absolute(folder).string() + "\"";
      std::system(command.c_str());
      statusMessage_ = "Opened " + folder.generic_string();
    } catch (const std::filesystem::filesystem_error&) {
      statusMessage_ = "Could not open asset folder";
    }
  }
  ImGui::SameLine();
  ImGui::TextDisabled("PROJECT / Assets / %s", folders[activeAssetTab_]);
  ImGui::Separator();

  if (ImGui::BeginChild("AssetEntries", {0.0F, 0.0F}, true)) {
    try {
      std::vector<std::filesystem::directory_entry> entries;
      std::filesystem::create_directories(folder);
      for (const auto& entry : std::filesystem::recursive_directory_iterator(
             folder, std::filesystem::directory_options::skip_permission_denied)) {
        if (entry.is_regular_file() || entry.is_directory()) entries.push_back(entry);
      }
      std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        return a.path().generic_string() < b.path().generic_string();
      });
      if (entries.empty()) {
        ImGui::TextDisabled("No assets yet. Use ADD to open this folder and place files inside.");
      }
      for (const auto& entry : entries) {
        const auto relative = std::filesystem::relative(entry.path(), folder).generic_string();
        const bool directory = entry.is_directory();
        ImGui::TextColored(
          directory ? ImVec4(0.72F, 0.64F, 1.0F, 1.0F) : ImVec4(0.78F, 0.80F, 0.87F, 1.0F),
          "%s %s", directory ? "[DIR]" : "[FILE]", relative.c_str());
      }
    } catch (const std::filesystem::filesystem_error&) {
      ImGui::TextDisabled("Could not read this asset folder.");
    }
  }
  ImGui::EndChild();
  ImGui::End();
}

void EditorLayer::renderScriptEditor(Scene& scene, ScriptSystem& scripts) {
  ImGui::SetNextWindowSize({900.0F, 640.0F}, ImGuiCond_FirstUseEver);
  ImGui::Begin("RAGE Lua Script Editor", &scriptEditorVisible_, ImGuiWindowFlags_NoCollapse);
  ImGui::TextDisabled("LUA 5.4 | %s", scriptEditorPath_.filename().string().c_str());
  ImGui::InputTextMultiline("##LuaSource", scriptEditorBuffer_.data(), scriptEditorBuffer_.size(),
                            {-1.0F, -ImGui::GetFrameHeightWithSpacing() * 3.0F},
                            ImGuiInputTextFlags_AllowTabInput);

  const auto reloadAssignedScripts = [&]() {
    // Lua on_create/on_destroy callbacks may mutate the scene. Keep stable IDs,
    // then resolve each entity again after every callback.
    std::vector<std::uint64_t> matchingEntityIds;
    for (const auto& entity : scene.entities()) {
      if (entity.script &&
          std::filesystem::path(entity.script->assetPath) == scriptEditorPath_) {
        matchingEntityIds.push_back(entity.id);
      }
    }
    if (matchingEntityIds.empty()) {
      scriptEditorStatus_ = "No scene entity currently references this script.";
      return;
    }
    for (const std::uint64_t entityId : matchingEntityIds) {
      const Entity* entity = scene.findEntity(entityId);
      if (!entity || !entity->script ||
          std::filesystem::path(entity->script->assetPath) != scriptEditorPath_) continue;
      std::string reloadError;
      if (!scripts.reloadLua(entityId, scene, &reloadError)) {
        scriptEditorStatus_ = "Reload failed: " + reloadError;
        return;
      }
    }
    scriptEditorStatus_ = "Saved and reloaded successfully.";
  };

  if (ImGui::Button("SAVE FILE")) {
    try {
      std::ofstream output(scriptEditorPath_, std::ios::binary | std::ios::trunc);
      output << scriptEditorBuffer_.data();
      output.close();
      if (!output) throw std::runtime_error("Disk write failed.");
      if (playModeSession_.isPlaying()) {
        reloadAssignedScripts();
      } else {
        scriptEditorStatus_ = "Saved. Lua behavior will load when Play starts.";
      }
    } catch (const std::exception& exception) {
      scriptEditorStatus_ = "Save failed: " + std::string(exception.what());
    }
  }
  ImGui::SameLine();
  if (ImGui::Button("RELOAD")) {
    if (playModeSession_.isPlaying()) {
      reloadAssignedScripts();
    } else {
      scriptEditorStatus_ = "Lua behavior will load when Play starts.";
    }
  }
  ImGui::SameLine();
  if (ImGui::Button("CLOSE")) scriptEditorVisible_ = false;
  if (!scriptEditorStatus_.empty()) ImGui::TextWrapped("%s", scriptEditorStatus_.c_str());
  ImGui::End();
}

void EditorLayer::renderScriptConsole(ScriptSystem& scripts) {
  ImGui::SetNextWindowSize({720.0F, 300.0F}, ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("RAGE Script Console", &scriptConsoleVisible_, ImGuiWindowFlags_NoCollapse)) {
    ImGui::End();
    return;
  }
  const auto& entries = scripts.logs();
  if (ImGui::Button("CLEAR OUTPUT")) scripts.clearLogs();
  ImGui::SameLine();
  ImGui::TextDisabled("%zu / 500 messages", entries.size());
  ImGui::Separator();
  if (ImGui::BeginChild("RageScriptOutput", {0.0F, 0.0F}, true)) {
    if (entries.empty()) {
      ImGui::TextDisabled("No script output yet. Use rage.log(message) or run a Lua behaviour.");
    } else {
      for (const auto& entry : entries) {
        const ImVec4 color = entry.level == "ERROR" ? ImVec4(1.0F, 0.38F, 0.32F, 1.0F) :
          entry.level == "WARN" || entry.level == "WARNING" ? ImVec4(1.0F, 0.76F, 0.30F, 1.0F) :
          ImVec4(0.72F, 0.82F, 0.94F, 1.0F);
        ImGui::TextColored(color, "[%s] [Entity %llu] %s", entry.level.c_str(),
          static_cast<unsigned long long>(entry.entityId), entry.message.c_str());
      }
      if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 8.0F) ImGui::SetScrollHereY(1.0F);
    }
  }
  ImGui::EndChild();
  ImGui::End();
}

void EditorLayer::saveUiCanvas() {
  if (playModeSession_.isPlaying()) {
    statusMessage_ = "Stop Play Mode before saving the UI canvas.";
    return;
  }
  if (!projectLoaded_ || activeProjectPath_.empty()) return;
  std::string error;
  const auto path = activeProjectPath_ / "Assets" / "UI" / "Main.rageui.json";
  if (uiCanvas_.save(path, &error)) statusMessage_ = "Saved UI canvas: " + path.filename().string();
  else statusMessage_ = "UI canvas save failed: " + error;
}

void EditorLayer::loadUiCanvas() {
  uiCanvas_ = UiCanvas{};
  selectedUiElement_ = 0;
  if (activeProjectPath_.empty()) return;
  const auto path = activeProjectPath_ / "Assets" / "UI" / "Main.rageui.json";
  if (!std::filesystem::is_regular_file(path)) return;
  std::string error;
  if (!uiCanvas_.load(path, &error)) {
    projectManagerStatus_ = "UI canvas could not be loaded: " + error;
  }
}

void EditorLayer::renderUiDesigner() {
  ImGui::SetNextWindowSize({1120.0F, 720.0F}, ImGuiCond_FirstUseEver);
  ImGui::Begin("RAGE UI Designer", &uiDesignerVisible_, ImGuiWindowFlags_NoCollapse);
  glm::vec2 referenceResolution = uiCanvas_.referenceResolution();
  ImGui::TextDisabled("CANVAS");
  ImGui::SameLine();
  ImGui::SetNextItemWidth(160.0F);
  if (ImGui::DragFloat2("##CanvasResolution", &referenceResolution.x, 1.0F,
                        320.0F, 8192.0F, "%.0f x")) {
    uiCanvas_.setReferenceResolution(referenceResolution);
  }
  ImGui::SameLine();
  ImGui::Checkbox("Snap to Grid", &uiGridSnap_);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(70.0F);
  ImGui::DragFloat("##UiGridSize", &uiGridSize_, 1.0F, 1.0F, 100.0F, "%.0f px");
  ImGui::SameLine();
  ImGui::Checkbox("Preview Interaction", &uiPreviewInteraction_);
  if (ImGui::Button("+ Panel")) {
    auto& element = uiCanvas_.create(UiElementType::Panel, "Panel");
    element.position = {100.0F, 100.0F};
    selectedUiElement_ = element.id;
  }
  ImGui::SameLine();
  if (ImGui::Button("+ Text")) {
    auto& element = uiCanvas_.create(UiElementType::Text, "Text");
    element.position = {140.0F, 130.0F};
    selectedUiElement_ = element.id;
  }
  ImGui::SameLine();
  if (ImGui::Button("+ Button")) {
    auto& element = uiCanvas_.create(UiElementType::Button, "New Button");
    element.position = {140.0F, 210.0F};
    selectedUiElement_ = element.id;
  }
  ImGui::SameLine();
  if (ImGui::Button("+ Image")) {
    auto& element = uiCanvas_.create(UiElementType::Image, "Image");
    element.position = {140.0F, 300.0F};
    selectedUiElement_ = element.id;
  }
  ImGui::SameLine();
  if (ImGui::Button("+ Progress")) {
    auto& element = uiCanvas_.create(UiElementType::ProgressBar, "Loading");
    element.position = {140.0F, 500.0F};
    selectedUiElement_ = element.id;
  }
  ImGui::SameLine();
  if (ImGui::Button("+ Checkbox")) {
    auto& element = uiCanvas_.create(UiElementType::Checkbox, "Enable sound");
    element.position = {140.0F, 560.0F};
    selectedUiElement_ = element.id;
  }
  ImGui::SameLine();
  if (ImGui::Button("+ Slider")) {
    auto& element = uiCanvas_.create(UiElementType::Slider, "Music volume");
    element.position = {140.0F, 620.0F};
    selectedUiElement_ = element.id;
  }
  ImGui::SameLine();
  if (ImGui::Button("SAVE CANVAS")) saveUiCanvas();

  ImGui::Separator();
  if (ImGui::BeginTable("UiDesignerColumns", 3,
      ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV |
      ImGuiTableFlags_SizingStretchProp)) {
    ImGui::TableSetupColumn("Hierarchy", ImGuiTableColumnFlags_WidthFixed, 205.0F);
    ImGui::TableSetupColumn("Preview", ImGuiTableColumnFlags_WidthStretch, 2.0F);
    ImGui::TableSetupColumn("Properties", ImGuiTableColumnFlags_WidthFixed, 260.0F);
    ImGui::TableNextRow();

    ImGui::TableSetColumnIndex(0);
    ImGui::TextDisabled("ELEMENT TREE");
    ImGui::BeginChild("UiHierarchyList", {0.0F, -1.0F}, true);
    for (const auto& element : uiCanvas_.elements()) {
      const char* prefix = element.type == UiElementType::Panel ? "[P] " :
        element.type == UiElementType::Text ? "[T] " :
        element.type == UiElementType::Button ? "[B] " :
        element.type == UiElementType::Image ? "[I] " :
        element.type == UiElementType::ProgressBar ? "[Progress] " :
        element.type == UiElementType::Checkbox ? "[Check] " : "[Slider] ";
      unsigned int depth = 0;
      const UiElement* parent = element.parentId != 0 ? uiCanvas_.find(element.parentId) : nullptr;
      while (parent && depth < 8U) {
        ++depth;
        parent = parent->parentId != 0 ? uiCanvas_.find(parent->parentId) : nullptr;
      }
      const std::string label = std::string(depth * 2U, ' ') + prefix +
        (element.text.empty() ? "Element" : element.text) + "##" + std::to_string(element.id);
      if (ImGui::Selectable(label.c_str(), selectedUiElement_ == element.id)) {
        selectedUiElement_ = element.id;
        std::fill(uiElementTextBuffer_.begin(), uiElementTextBuffer_.end(), '\0');
        std::copy_n(element.text.c_str(), std::min(element.text.size(), uiElementTextBuffer_.size() - 1U),
                    uiElementTextBuffer_.data());
      }
    }
    ImGui::EndChild();

    ImGui::TableSetColumnIndex(1);
    ImGui::TextDisabled("LIVE LAYOUT PREVIEW");
    ImGui::BeginChild("UiCanvasPreview", {0.0F, -1.0F}, true,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const ImVec2 canvasOrigin = ImGui::GetCursorScreenPos();
    ImVec2 canvasSize = ImGui::GetContentRegionAvail();
    canvasSize.x = std::max(canvasSize.x, 320.0F);
    canvasSize.y = std::max(canvasSize.y, 220.0F);
    const glm::vec2 designResolution = uiCanvas_.referenceResolution();
    const float scale = std::min(canvasSize.x / designResolution.x, canvasSize.y / designResolution.y);
    const ImVec2 logicalCanvas{designResolution.x * scale, designResolution.y * scale};
    const ImVec2 canvasEnd{canvasOrigin.x + logicalCanvas.x, canvasOrigin.y + logicalCanvas.y};
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(canvasOrigin, canvasEnd, IM_COL32(18, 21, 30, 255), 5.0F);
    if (uiGridSnap_) {
      const float gridStep = uiGridSize_ * scale;
      for (float gridX = canvasOrigin.x + gridStep; gridX < canvasEnd.x; gridX += gridStep)
        draw->AddLine({gridX, canvasOrigin.y}, {gridX, canvasEnd.y}, IM_COL32(55, 61, 77, 90));
      for (float gridY = canvasOrigin.y + gridStep; gridY < canvasEnd.y; gridY += gridStep)
        draw->AddLine({canvasOrigin.x, gridY}, {canvasEnd.x, gridY}, IM_COL32(55, 61, 77, 90));
    }
    draw->AddRect(canvasOrigin, canvasEnd, IM_COL32(112, 93, 170, 255), 5.0F, 0, 1.5F);
    for (const auto& element : uiCanvas_.elements()) {
      if (!element.visible) continue;
      const UiRect rect = uiCanvas_.absoluteRect(element.id);
      const ImVec2 p0{canvasOrigin.x + rect.position.x * scale,
                      canvasOrigin.y + rect.position.y * scale};
      const ImVec2 p1{p0.x + rect.size.x * scale, p0.y + rect.size.y * scale};
      const float alpha = element.opacity * element.backgroundColor.a;
      const ImVec4 backgroundColor{
        element.backgroundColor.r, element.backgroundColor.g,
        element.backgroundColor.b, alpha
      };
      const ImVec4 uiTextColor{
        element.textColor.r, element.textColor.g,
        element.textColor.b, element.textColor.a
      };
      const ImU32 fill = ImGui::ColorConvertFloat4ToU32(backgroundColor);
      const ImU32 textColor = ImGui::ColorConvertFloat4ToU32(uiTextColor);
      const bool selected = selectedUiElement_ == element.id;
      const float radius = element.cornerRadius * scale;
      switch (element.type) {
        case UiElementType::Panel:
          draw->AddRectFilled(p0, p1, fill, radius);
          break;
        case UiElementType::Text:
          break;
        case UiElementType::Button:
          draw->AddRectFilled(p0, p1, fill, radius);
          draw->AddText({p0.x + 10.0F * scale, p0.y + 8.0F * scale}, textColor, element.text.c_str());
          break;
        case UiElementType::Image:
          draw->AddRectFilled(p0, p1, IM_COL32(50, 59, 78, 255), radius);
          draw->AddRect(p0, p1, IM_COL32(142, 150, 178, 255), radius);
          draw->AddText({p0.x + 8.0F, p0.y + 8.0F}, textColor,
                        element.assetPath.empty() ? "IMAGE ASSET" : element.assetPath.c_str());
          break;
        case UiElementType::ProgressBar: {
          draw->AddRectFilled(p0, p1, IM_COL32(45, 51, 66, 255), radius);
          const ImVec2 progressEnd{p0.x + (p1.x - p0.x) * std::clamp(element.value, 0.0F, 1.0F), p1.y};
          draw->AddRectFilled(p0, progressEnd, fill, radius);
          break;
        }
        case UiElementType::Checkbox:
          draw->AddRectFilled(p0, p1, fill, radius);
          draw->AddRect({p0.x + 7.0F, p0.y + 7.0F},
                        {p0.x + 23.0F, p0.y + 23.0F}, textColor, 2.0F);
          if (element.value >= 0.5F) draw->AddLine({p0.x + 9.0F, p0.y + 15.0F},
            {p0.x + 21.0F, p0.y + 15.0F}, textColor, 2.0F);
          draw->AddText({p0.x + 31.0F, p0.y + 8.0F}, textColor, element.text.c_str());
          break;
        case UiElementType::Slider: {
          draw->AddRectFilled(p0, p1, fill, radius);
          const float centerY = (p0.y + p1.y) * 0.5F;
          draw->AddLine({p0.x + 12.0F, centerY}, {p1.x - 12.0F, centerY}, textColor, 2.0F);
          const float amount = (element.value - element.minimum) /
            std::max(element.maximum - element.minimum, 0.0001F);
          const float knobX = p0.x + 12.0F + std::clamp(amount,0.0F,1.0F) * std::max(p1.x-p0.x-24.0F,1.0F);
          draw->AddCircleFilled({knobX, centerY}, std::max(4.0F, 7.0F * scale), textColor);
          draw->AddText({p0.x + 7.0F, p0.y + 3.0F}, textColor, element.text.c_str());
          break;
        }
      }
      if (element.type == UiElementType::Text) {
        draw->AddText(nullptr, element.fontSize * scale, p0, textColor, element.text.c_str());
      }
      if (selected) draw->AddRect(p0, p1, IM_COL32(190, 157, 255, 255), 1.0F, 0, 2.0F);
    }

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool mouseInsideCanvas = mouse.x >= canvasOrigin.x && mouse.y >= canvasOrigin.y &&
      mouse.x <= canvasEnd.x && mouse.y <= canvasEnd.y;
    const glm::vec2 logicalPoint{
      (mouse.x - canvasOrigin.x) / scale,
      (mouse.y - canvasOrigin.y) / scale
    };
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        ImGui::IsWindowHovered() && mouseInsideCanvas) {
      const auto hit = uiCanvas_.hitTest(logicalPoint);
      if (hit) {
        selectedUiElement_ = *hit;
        if (UiElement* element = uiCanvas_.find(*hit)) {
          std::fill(uiElementTextBuffer_.begin(), uiElementTextBuffer_.end(), '\0');
          std::copy_n(element->text.c_str(), std::min(element->text.size(), uiElementTextBuffer_.size() - 1U),
                      uiElementTextBuffer_.data());
          if (uiPreviewInteraction_ && element->enabled) {
            if (element->type == UiElementType::Checkbox) {
              element->value = element->value >= 0.5F ? 0.0F : 1.0F;
            } else if (element->type == UiElementType::Slider) {
              const UiRect rect = uiCanvas_.absoluteRect(element->id);
              const float amount = std::clamp((logicalPoint.x - rect.position.x) /
                                              std::max(element->size.x, 1.0F), 0.0F, 1.0F);
              element->value = element->minimum + amount * (element->maximum - element->minimum);
            } else if (element->type == UiElementType::Button) {
              statusMessage_ = "UI preview button activated: " + element->text;
            }
          } else {
            const UiRect rect = uiCanvas_.absoluteRect(element->id);
            uiDragOffset_ = logicalPoint - rect.position;
            uiDesignerDragging_ = true;
          }
        }
      } else {
        selectedUiElement_ = 0;
        uiDesignerDragging_ = false;
      }
    }
    if (uiDesignerDragging_ && !uiPreviewInteraction_ &&
        ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      if (UiElement* dragged = uiCanvas_.find(selectedUiElement_)) {
        glm::vec2 desiredAbsolute = logicalPoint - uiDragOffset_;
        if (dragged->parentId != 0)
          desiredAbsolute -= uiCanvas_.absoluteRect(dragged->parentId).position;
        if (uiGridSnap_) {
          const float step = std::max(uiGridSize_, 1.0F);
          desiredAbsolute = glm::round(desiredAbsolute / step) * step;
        }
        dragged->position = desiredAbsolute;
      }
    }
    if (uiPreviewInteraction_ && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        selectedUiElement_ != 0 && mouseInsideCanvas) {
      if (UiElement* active = uiCanvas_.find(selectedUiElement_);
          active && active->enabled && active->type == UiElementType::Slider) {
        const UiRect rect = uiCanvas_.absoluteRect(active->id);
        const float amount = std::clamp((logicalPoint.x - rect.position.x) /
                                        std::max(active->size.x, 1.0F), 0.0F, 1.0F);
        active->value = active->minimum + amount * (active->maximum - active->minimum);
      }
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) uiDesignerDragging_ = false;
    ImGui::Dummy(logicalCanvas);
    ImGui::EndChild();

    ImGui::TableSetColumnIndex(2);
    ImGui::TextDisabled("INSPECTOR");
    UiElement* selected = uiCanvas_.find(selectedUiElement_);
    if (!selected) {
      ImGui::TextWrapped("Select an element in the hierarchy or preview.");
    } else {
      ImGui::Text("ID: %llu", static_cast<unsigned long long>(selected->id));
      const char* anchors[] = {"Top Left","Top Center","Top Right","Middle Left","Center",
        "Middle Right","Bottom Left","Bottom Center","Bottom Right"};
      int anchor = static_cast<int>(selected->anchor);
      if (ImGui::Combo("Anchor", &anchor, anchors, IM_ARRAYSIZE(anchors)))
        selected->anchor = static_cast<UiAnchor>(anchor);
      std::vector<std::string> parentLabels{"Canvas Root"};
      std::vector<std::uint64_t> parentIds{0};
      for (const auto& candidate : uiCanvas_.elements()) {
        if (candidate.type == UiElementType::Panel && candidate.id != selected->id) {
          parentLabels.push_back(candidate.text.empty()
            ? "Panel " + std::to_string(candidate.id) : candidate.text);
          parentIds.push_back(candidate.id);
        }
      }
      std::vector<const char*> parentItems;
      parentItems.reserve(parentLabels.size());
      for (const auto& label : parentLabels) parentItems.push_back(label.c_str());
      int parentIndex = 0;
      for (std::size_t index = 0; index < parentIds.size(); ++index) {
        if (parentIds[index] == selected->parentId) {
          parentIndex = static_cast<int>(index);
          break;
        }
      }
      if (ImGui::Combo("Parent Panel", &parentIndex, parentItems.data(),
                       static_cast<int>(parentItems.size()))) {
        if (!uiCanvas_.setParent(selected->id, parentIds[static_cast<std::size_t>(parentIndex)]))
          statusMessage_ = "UI parent change rejected: only Panels can contain children and cycles are not allowed.";
      }
      ImGui::InputText("Text / Label", uiElementTextBuffer_.data(), uiElementTextBuffer_.size());
      selected->text = uiElementTextBuffer_.data();
      ImGui::DragFloat2("Position", &selected->position.x, 1.0F);
      ImGui::DragFloat2("Size", &selected->size.x, 1.0F, 1.0F, 8192.0F);
      ImGui::ColorEdit4("Background", &selected->backgroundColor.x);
      ImGui::ColorEdit4("Text Color", &selected->textColor.x);
      ImGui::SliderFloat("Opacity", &selected->opacity, 0.0F, 1.0F);
      ImGui::SliderFloat("Corner Radius", &selected->cornerRadius, 0.0F, 64.0F);
      ImGui::SliderFloat("Font Size", &selected->fontSize, 6.0F, 160.0F);
      if (selected->type == UiElementType::ProgressBar ||
          selected->type == UiElementType::Checkbox ||
          selected->type == UiElementType::Slider) {
        ImGui::SliderFloat("Value", &selected->value, 0.0F, 1.0F);
      }
      if (selected->type == UiElementType::Slider) {
        ImGui::DragFloat("Minimum", &selected->minimum, 0.1F);
        ImGui::DragFloat("Maximum", &selected->maximum, 0.1F);
        selected->maximum = std::max(selected->maximum, selected->minimum + 0.0001F);
      }
      ImGui::Checkbox("Visible", &selected->visible);
      ImGui::Checkbox("Enabled", &selected->enabled);
      if (ImGui::Button("DUPLICATE ELEMENT", {-1.0F, 26.0F})) {
        const UiElement original = *selected;
        UiElement& duplicate = uiCanvas_.create(original.type, original.text + " Copy");
        const std::uint64_t newId = duplicate.id;
        duplicate = original;
        duplicate.id = newId;
        duplicate.text = original.text + " Copy";
        duplicate.position += glm::vec2(20.0F);
        selectedUiElement_ = newId;
        std::fill(uiElementTextBuffer_.begin(), uiElementTextBuffer_.end(), '\\0');
        std::copy_n(duplicate.text.c_str(),
                    std::min(duplicate.text.size(), uiElementTextBuffer_.size() - 1U),
                    uiElementTextBuffer_.data());
      }
      if (ImGui::Button("DELETE ELEMENT", {-1.0F, 28.0F})) {
        uiCanvas_.remove(selected->id);
        selectedUiElement_ = 0;
      }
    }
    ImGui::EndTable();
  }
  ImGui::End();
}

void EditorLayer::saveCurrentProject(const Scene& scene) {
  if (!projectLoaded_) return;
  saveScene(scene);
  saveProjectSettings();
  saveUiCanvas();
}

void EditorLayer::saveScene(const Scene& scene) {
  if (playModeSession_.isPlaying()) {
    statusMessage_ = "Stop Play Mode before saving. Runtime changes are temporary.";
    return;
  }
  std::string error;
  try { std::filesystem::create_directories(std::filesystem::path(scenePath_).parent_path()); }
  catch (const std::filesystem::filesystem_error& exception) {
    statusMessage_ = "Could not create scene folder: " + std::string(exception.what());
    return;
  }
  if (scene.save(scenePath_, &error)) {
    statusMessage_ = "Saved " + scenePath_;
    saveProjectSettings();
    saveUiCanvas();
  }
  else statusMessage_ = "Save failed: " + error;
}

void EditorLayer::loadScene(Scene& scene) {
  if (playModeSession_.isPlaying()) {
    statusMessage_ = "Stop Play Mode before reloading the scene.";
    return;
  }
  std::string error;
  if (scene.load(scenePath_, &error)) {
    selectedEntity_ = scene.entities().empty() ? 0 : scene.entities().front().id;
    selectionInitialized_ = true;
    gizmoDragging_ = false;
    gizmoDragAxis_ = GizmoAxis::None;
    gizmoStartEntityId_ = 0;
    undoHistory_.clear();
    redoHistory_.clear();
    statusMessage_ = "Loaded " + scenePath_;
  } else {
    statusMessage_ = "Load failed: " + error;
  }
}


void EditorLayer::recordCommand(Scene& scene, const SceneSnapshot& before,
                                  std::string label) {
  // Runtime edits are temporary and must not leak into the authored undo stack.
  if (playModeSession_.isPlaying()) return;
  if (undoHistory_.size() >= 128) undoHistory_.erase(undoHistory_.begin());
  EditorCommand command;
  command.before = before;
  command.after = scene.snapshot();
  command.label = std::move(label);
  undoHistory_.push_back(std::move(command));
  redoHistory_.clear();
}

void EditorLayer::applySceneSnapshot(Scene& scene, const SceneSnapshot& snapshot) {
  scene.restore(snapshot);
  if (!scene.findEntity(selectedEntity_)) {
    selectedEntity_ = scene.entities().empty() ? 0 : scene.entities().front().id;
  }
  gizmoDragging_ = false;
  gizmoDragAxis_ = GizmoAxis::None;
  gizmoDragPlane_ = GizmoPlane::None;
  gizmoStartEntityId_ = 0;
  inspectorEditActive_ = false;
}

} // namespace rage
