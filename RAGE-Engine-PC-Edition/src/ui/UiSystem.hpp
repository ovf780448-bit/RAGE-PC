#pragma once

#include <glm/glm.hpp>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace rage {

enum class UiElementType : std::uint8_t {
  Panel = 0, Text = 1, Button = 2, Image = 3, ProgressBar = 4,
  Checkbox = 5, Slider = 6
};

enum class UiAnchor : std::uint8_t {
  TopLeft = 0, TopCenter = 1, TopRight = 2,
  MiddleLeft = 3, Center = 4, MiddleRight = 5,
  BottomLeft = 6, BottomCenter = 7, BottomRight = 8
};

struct UiElement {
  std::uint64_t id{0};
  std::uint64_t parentId{0};
  UiElementType type{UiElementType::Panel};
  UiAnchor anchor{UiAnchor::TopLeft};
  glm::vec2 position{0.0F};
  glm::vec2 size{100.0F, 40.0F};
  std::string text;
  std::string assetPath;
  glm::vec4 backgroundColor{0.12F, 0.14F, 0.19F, 1.0F};
  glm::vec4 textColor{0.94F, 0.95F, 1.0F, 1.0F};
  float value{0.0F};
  float minimum{0.0F};
  float maximum{1.0F};
  float fontSize{20.0F};
  float cornerRadius{6.0F};
  float opacity{1.0F};
  bool visible{true};
  bool enabled{true};
};

struct UiRect {
  glm::vec2 position{0.0F};
  glm::vec2 size{0.0F};
};

class UiCanvas final {
public:
  UiElement& create(UiElementType type, std::string text = {});
  bool remove(std::uint64_t id);
  bool setParent(std::uint64_t childId, std::uint64_t parentId);
  UiElement* find(std::uint64_t id);
  const UiElement* find(std::uint64_t id) const;
  [[nodiscard]] UiRect absoluteRect(std::uint64_t id) const;
  [[nodiscard]] UiRect absoluteRect(std::uint64_t id, const glm::vec2& referenceResolution) const;
  [[nodiscard]] std::optional<std::uint64_t> hitTest(const glm::vec2& point) const;
  [[nodiscard]] std::optional<std::uint64_t> hitTest(
    const glm::vec2& point, const glm::vec2& referenceResolution) const;
  [[nodiscard]] const std::vector<UiElement>& elements() const noexcept { return elements_; }
  [[nodiscard]] glm::vec2 referenceResolution() const noexcept { return referenceResolution_; }
  void setReferenceResolution(glm::vec2 size);

  bool save(const std::filesystem::path& path, std::string* error = nullptr) const;
  bool load(const std::filesystem::path& path, std::string* error = nullptr);

private:
  bool isDescendant(std::uint64_t candidate, std::uint64_t ancestor) const;
  UiRect absoluteRectRecursive(std::uint64_t id, unsigned int depth,
                               const glm::vec2& referenceResolution) const;
  std::vector<UiElement> elements_;
  std::uint64_t nextId_{1};
  glm::vec2 referenceResolution_{1920.0F, 1080.0F};
};

} // namespace rage
