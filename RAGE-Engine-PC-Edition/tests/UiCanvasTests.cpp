#include "ui/UiSystem.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}
}

int main() {
  namespace fs=std::filesystem;
  const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path path=fs::temp_directory_path()/("RAGE_UiCanvas_"+std::to_string(stamp)+".rageui.json");
  try {
    rage::UiCanvas canvas;
    canvas.setReferenceResolution({1920.0F,1080.0F});
    auto& panel=canvas.create(rage::UiElementType::Panel,"HUD Root");
    panel.position={100.0F,80.0F};
    panel.size={600.0F,300.0F};
    const std::uint64_t panelId = panel.id;
    auto& button=canvas.create(rage::UiElementType::Button,"Start Game");
    button.position={24.0F,32.0F};
    button.size={220.0F,56.0F};
    button.anchor=rage::UiAnchor::TopLeft;
    const std::uint64_t buttonId = button.id;
    require(canvas.setParent(buttonId,panelId),"Button should be parented to the panel.");

    const rage::UiRect buttonRect=canvas.absoluteRect(buttonId);
    require(std::abs(buttonRect.position.x-124.0F)<1.0e-4F &&
            std::abs(buttonRect.position.y-112.0F)<1.0e-4F,
            "Child UI position must be relative to its parent panel.");
    const glm::vec2 hitPoint=buttonRect.position+buttonRect.size*0.5F;
    require(canvas.hitTest(hitPoint).has_value() && *canvas.hitTest(hitPoint)==buttonId,
            "UI hit testing should return the top-most interactive/control element.");
    require(!canvas.setParent(panelId,buttonId),
            "UI hierarchy must reject parent cycles and non-panel parents.");

    auto& slider=canvas.create(rage::UiElementType::Slider,"Music");
    slider.anchor=rage::UiAnchor::Center;
    slider.position={10.0F,-10.0F};
    slider.size={200.0F,40.0F};
    slider.minimum=0.0F;
    slider.maximum=1.0F;
    slider.value=0.75F;
    const rage::UiRect centered=canvas.absoluteRect(slider.id);
    require(std::abs(centered.position.x-870.0F)<1.0e-4F &&
            std::abs(centered.position.y-510.0F)<1.0e-4F,
            "Center anchor must use reference resolution and element pivot.");

    std::string error;
    require(canvas.save(path,&error),error.c_str());
    rage::UiCanvas loaded;
    require(loaded.load(path,&error),error.c_str());
    require(loaded.elements().size()==3U,"UI canvas should reload all seven-type schema elements.");
    const auto* loadedButton=loaded.find(buttonId);
    const auto* loadedSlider=loaded.find(slider.id);
    require(loadedButton && loadedButton->parentId==panelId &&
            loadedButton->text=="Start Game","UI parent/text properties must persist.");
    require(loadedSlider && std::abs(loadedSlider->value-0.75F)<1.0e-5F,
            "UI control values must persist.");

    require(loaded.remove(panelId),"Removing a panel should succeed.");
    require(!loaded.find(buttonId),"Removing a panel should also remove its descendants.");

    std::error_code ignored;
    fs::remove(path,ignored);
    std::cout << "UI canvas tests passed: parent hierarchy, anchors, hit testing and persistence.\n";
    return 0;
  } catch(const std::exception& exception) {
    std::error_code ignored;
    fs::remove(path,ignored);
    std::cerr << "UI canvas test failed: " << exception.what() << '\n';
    return 1;
  }
}
