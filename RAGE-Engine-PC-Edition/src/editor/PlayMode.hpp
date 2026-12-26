#pragma once

#include "scene/Scene.hpp"

#include <optional>

namespace rage {

// Owns the edit-time snapshot for one Play Mode session. Runtime changes are
// intentionally discarded when the session ends.
class PlayModeSession final {
public:
  [[nodiscard]] bool isPlaying() const noexcept {
    return editSnapshot_.has_value();
  }

  bool begin(const Scene& scene) {
    if (editSnapshot_) return false;
    editSnapshot_ = scene.snapshot();
    return true;
  }

  bool stop(Scene& scene) {
    if (!editSnapshot_) return false;
    scene.restore(*editSnapshot_);
    editSnapshot_.reset();
    return true;
  }

private:
  std::optional<SceneSnapshot> editSnapshot_;
};

} // namespace rage
