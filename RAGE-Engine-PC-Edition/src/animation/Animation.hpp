#pragma once

#include "scene/Scene.hpp"

#include <glm/glm.hpp>
#include <vector>

namespace rage {

struct TransformKeyframe {
  float timeSeconds{0.0F};
  TransformComponent transform;
};

class AnimationClip final {
public:
  void addKeyframe(const TransformKeyframe& keyframe);
  [[nodiscard]] float duration() const noexcept;
  [[nodiscard]] bool empty() const noexcept { return keyframes_.empty(); }
  [[nodiscard]] TransformComponent sample(float timeSeconds, bool looping = false) const;

private:
  std::vector<TransformKeyframe> keyframes_;
};

struct AnimationPlayer {
  const AnimationClip* clip{nullptr};
  float timeSeconds{0.0F};
  float playbackSpeed{1.0F};
  bool looping{true};
  bool playing{true};
};

class AnimationSystem final {
public:
  void update(AnimationPlayer& player, TransformComponent& target, float deltaSeconds) const;
};

} // namespace rage
