#include "ui/UiSystem.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <utility>

namespace rage {
namespace {
using Json = nlohmann::json;

Json toJson(const glm::vec2& value) { return Json::array({value.x, value.y}); }
Json toJson(const glm::vec4& value) { return Json::array({value.x, value.y, value.z, value.w}); }

glm::vec2 vec2FromJson(const Json& value, const glm::vec2& fallback) {
  if (!value.is_array() || value.size() != 2) return fallback;
  return {value[0].get<float>(), value[1].get<float>()};
}

glm::vec4 vec4FromJson(const Json& value, const glm::vec4& fallback) {
  if (!value.is_array() || value.size() != 4) return fallback;
  return {value[0].get<float>(), value[1].get<float>(),
          value[2].get<float>(), value[3].get<float>()};
}

std::size_t safeEnum(std::size_t value, std::size_t maxValue, const char* label) {
  if (value > maxValue) throw std::runtime_error(std::string("Invalid UI ") + label + " value.");
  return value;
}
}

UiElement& UiCanvas::create(UiElementType type, std::string text) {
  UiElement element;
  element.id = nextId_++;
  element.type = type;
  element.text = std::move(text);
  switch (type) {
    case UiElementType::Panel:
      element.size = {420.0F, 240.0F};
      element.backgroundColor = {0.055F, 0.065F, 0.09F, 0.92F};
      break;
    case UiElementType::Text:
      element.size = {320.0F, 48.0F};
      element.backgroundColor.w = 0.0F;
      break;
    case UiElementType::Button:
      element.size = {220.0F, 56.0F};
      element.text = element.text.empty() ? "Button" : element.text;
      break;
    case UiElementType::Image:
      element.size = {256.0F, 160.0F};
      break;
    case UiElementType::ProgressBar:
      element.size = {300.0F, 24.0F};
      element.value = 0.5F;
      break;
    case UiElementType::Checkbox:
      element.size = {260.0F, 36.0F};
      element.value = 0.0F;
      break;
    case UiElementType::Slider:
      element.size = {300.0F, 44.0F};
      element.value = 0.5F;
      break;
  }
  elements_.push_back(std::move(element));
  return elements_.back();
}

UiElement* UiCanvas::find(std::uint64_t id) {
  const auto found = std::find_if(elements_.begin(), elements_.end(),
    [id](const UiElement& element) { return element.id == id; });
  return found == elements_.end() ? nullptr : &*found;
}

const UiElement* UiCanvas::find(std::uint64_t id) const {
  const auto found = std::find_if(elements_.begin(), elements_.end(),
    [id](const UiElement& element) { return element.id == id; });
  return found == elements_.end() ? nullptr : &*found;
}

bool UiCanvas::isDescendant(std::uint64_t candidate, std::uint64_t ancestor) const {
  const UiElement* current = find(candidate);
  unsigned int depth = 0;
  while (current && current->parentId != 0 && depth++ < 128U) {
    if (current->parentId == ancestor) return true;
    current = find(current->parentId);
  }
  return false;
}

bool UiCanvas::setParent(std::uint64_t childId, std::uint64_t parentId) {
  UiElement* child = find(childId);
  if (!child || childId == parentId) return false;
  if (parentId != 0 && !find(parentId)) return false;
  if (parentId != 0 && isDescendant(parentId, childId)) return false;
  if (parentId != 0) {
    const UiElement* parent = find(parentId);
    if (parent && parent->type != UiElementType::Panel) return false;
  }
  child->parentId = parentId;
  return true;
}

bool UiCanvas::remove(std::uint64_t id) {
  if (!find(id)) return false;
  std::vector<std::uint64_t> removing{id};
  for (std::size_t i = 0; i < removing.size(); ++i) {
    for (const auto& element : elements_) {
      if (element.parentId == removing[i]) removing.push_back(element.id);
    }
  }
  elements_.erase(std::remove_if(elements_.begin(), elements_.end(),
    [&removing](const UiElement& element) {
      return std::find(removing.begin(), removing.end(), element.id) != removing.end();
    }), elements_.end());
  return true;
}

void UiCanvas::setReferenceResolution(glm::vec2 size) {
  if (!std::isfinite(size.x) || !std::isfinite(size.y)) return;
  referenceResolution_ = glm::clamp(size, glm::vec2(320.0F, 180.0F), glm::vec2(8192.0F, 8192.0F));
}

UiRect UiCanvas::absoluteRectRecursive(std::uint64_t id, unsigned int depth,
                                       const glm::vec2& referenceResolution) const {
  const UiElement* element = find(id);
  if (!element || depth > 128U) return {};
  UiRect result{element->position, element->size};
  if (element->parentId != 0) {
    const UiRect parent = absoluteRectRecursive(element->parentId, depth + 1U, referenceResolution);
    result.position += parent.position;
  } else {
    const int anchor = static_cast<int>(element->anchor);
    const int column = anchor % 3;
    const int row = anchor / 3;
    const glm::vec2 target{
      column == 0 ? 0.0F : column == 1 ? referenceResolution.x * 0.5F : referenceResolution.x,
      row == 0 ? 0.0F : row == 1 ? referenceResolution.y * 0.5F : referenceResolution.y
    };
    const glm::vec2 pivot{
      column == 0 ? 0.0F : column == 1 ? element->size.x * 0.5F : element->size.x,
      row == 0 ? 0.0F : row == 1 ? element->size.y * 0.5F : element->size.y
    };
    result.position += target - pivot;
  }
  return result;
}

UiRect UiCanvas::absoluteRect(std::uint64_t id) const {
  return absoluteRect(id, referenceResolution_);
}

UiRect UiCanvas::absoluteRect(std::uint64_t id, const glm::vec2& referenceResolution) const {
  return absoluteRectRecursive(id, 0, referenceResolution);
}

std::optional<std::uint64_t> UiCanvas::hitTest(const glm::vec2& point) const {
  return hitTest(point, referenceResolution_);
}

std::optional<std::uint64_t> UiCanvas::hitTest(
    const glm::vec2& point, const glm::vec2& referenceResolution) const {
  for (auto it = elements_.rbegin(); it != elements_.rend(); ++it) {
    if (!it->visible) continue;
    const UiRect rect = absoluteRect(it->id, referenceResolution);
    const glm::vec2 local = point - rect.position;
    if (local.x >= 0.0F && local.y >= 0.0F &&
        local.x <= rect.size.x && local.y <= rect.size.y) return it->id;
  }
  return std::nullopt;
}

bool UiCanvas::save(const std::filesystem::path& path, std::string* error) const {
  try {
    Json root{
      {"format", "RAGE UI Canvas"},
      {"version", 2},
      {"referenceResolution", toJson(referenceResolution_)},
      {"elements", Json::array()}
    };
    for (const auto& element : elements_) {
      root["elements"].push_back({
        {"id", element.id}, {"parentId", element.parentId},
        {"type", static_cast<std::uint8_t>(element.type)},
        {"anchor", static_cast<std::uint8_t>(element.anchor)},
        {"position", toJson(element.position)}, {"size", toJson(element.size)},
        {"text", element.text}, {"assetPath", element.assetPath},
        {"backgroundColor", toJson(element.backgroundColor)},
        {"textColor", toJson(element.textColor)},
        {"value", element.value}, {"minimum", element.minimum},
        {"maximum", element.maximum}, {"fontSize", element.fontSize},
        {"cornerRadius", element.cornerRadius}, {"opacity", element.opacity},
        {"visible", element.visible}, {"enabled", element.enabled}
      });
    }
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    const auto temporary = std::filesystem::path(path.string() + ".tmp");
    {
      std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
      if (!output) throw std::runtime_error("Could not open UI canvas for writing.");
      output << root.dump(2);
      if (!output) throw std::runtime_error("UI canvas write failed.");
    }
    std::error_code ec;
    std::filesystem::remove(path, ec);
    ec.clear();
    std::filesystem::rename(temporary, path, ec);
    if (ec) throw std::runtime_error("Could not finalize UI canvas: " + ec.message());
    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

bool UiCanvas::load(const std::filesystem::path& path, std::string* error) {
  try {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("UI canvas file was not found.");
    Json root;
    input >> root;
    if (!root.is_object() || root.value("format", std::string{}) != "RAGE UI Canvas" ||
        root.value("version", 0) < 1 || root.value("version", 0) > 2 ||
        !root.contains("elements") || !root["elements"].is_array()) {
      throw std::runtime_error("Unsupported or malformed RAGE UI canvas.");
    }
    UiCanvas candidate;
    candidate.setReferenceResolution(vec2FromJson(
      root.value("referenceResolution", Json{}), candidate.referenceResolution_));
    std::uint64_t maxId = 0;
    for (const auto& item : root["elements"]) {
      UiElement element;
      element.id = item.at("id").get<std::uint64_t>();
      if (element.id == 0) throw std::runtime_error("UI element ID cannot be zero.");
      element.parentId = item.value("parentId", std::uint64_t{0});
      const auto type = safeEnum(item.value("type", 0U), 6U, "element type");
      element.type = static_cast<UiElementType>(type);
      const auto anchor = safeEnum(item.value("anchor", 0U), 8U, "anchor");
      element.anchor = static_cast<UiAnchor>(anchor);
      element.position = vec2FromJson(item.value("position", Json{}), glm::vec2(0.0F));
      element.size = glm::max(vec2FromJson(item.value("size", Json{}), glm::vec2(100.0F,40.0F)),
                              glm::vec2(1.0F));
      element.text = item.value("text", std::string{});
      element.assetPath = item.value("assetPath", std::string{});
      element.backgroundColor = vec4FromJson(item.value("backgroundColor", Json{}), element.backgroundColor);
      element.textColor = vec4FromJson(item.value("textColor", Json{}), element.textColor);
      element.value = std::clamp(item.value("value", 0.0F), 0.0F, 1.0F);
      element.minimum = item.value("minimum", 0.0F);
      element.maximum = std::max(item.value("maximum", 1.0F), element.minimum + 0.0001F);
      element.fontSize = std::clamp(item.value("fontSize", 20.0F), 6.0F, 160.0F);
      element.cornerRadius = std::clamp(item.value("cornerRadius", 6.0F), 0.0F, 64.0F);
      element.opacity = std::clamp(item.value("opacity", 1.0F), 0.0F, 1.0F);
      element.visible = item.value("visible", true);
      element.enabled = item.value("enabled", true);
      if (!std::isfinite(element.position.x) || !std::isfinite(element.position.y) ||
          !std::isfinite(element.size.x) || !std::isfinite(element.size.y)) {
        throw std::runtime_error("UI element contains non-finite geometry.");
      }
      maxId = std::max(maxId, element.id);
      candidate.elements_.push_back(std::move(element));
    }
    candidate.nextId_ = maxId + 1;
    for (const auto& element : candidate.elements_) {
      if (element.parentId != 0 &&
          (!candidate.find(element.parentId) || element.parentId == element.id ||
           candidate.isDescendant(element.parentId, element.id))) {
        throw std::runtime_error("UI element hierarchy is invalid or cyclic.");
      }
      if (element.parentId != 0) {
        const UiElement* parent = candidate.find(element.parentId);
        if (!parent || parent->type != UiElementType::Panel) {
          throw std::runtime_error("Only panels can contain UI children.");
        }
      }
    }
    *this = std::move(candidate);
    if (error) error->clear();
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

} // namespace rage
