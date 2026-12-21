#include "animation/Animation.hpp"

#include <algorithm>
#include <cmath>

namespace rage {

void AnimationClip::addKeyframe(const TransformKeyframe& keyframe) {
  TransformKeyframe safe = keyframe;
  safe.timeSeconds = std::max(0.0F, safe.timeSeconds);
  const auto insertion = std::lower_bound(keyframes_.begin(), keyframes_.end(), safe.timeSeconds,
    [](const TransformKeyframe& existing, float time) { return existing.timeSeconds < time; });
  if (insertion != keyframes_.end() && insertion->timeSeconds == safe.timeSeconds) {
    *insertion = safe;
  } else {
    keyframes_.insert(insertion, safe);
  }
}

float AnimationClip::duration() const noexcept {
  return keyframes_.empty() ? 0.0F : keyframes_.back().timeSeconds;
}

TransformComponent AnimationClip::sample(float timeSeconds, bool looping) const {
  if (keyframes_.empty()) return {};
  if (keyframes_.size() == 1) return keyframes_.front().transform;

  const float length = duration();
  float time = std::max(0.0F, timeSeconds);
  if (looping && length > 0.000001F) {
    time = std::fmod(time, length);
  } else {
    time = std::min(time, length);
  }

  const auto upper = std::upper_bound(keyframes_.begin(), keyframes_.end(), time,
    [](float value, const TransformKeyframe& key) { return value < key.timeSeconds; });
  if (upper == keyframes_.begin()) return upper->transform;
  if (upper == keyframes_.end()) return keyframes_.back().transform;

  const auto& first = *(upper - 1);
  const auto& second = *upper;
  const float span = second.timeSeconds - first.timeSeconds;
  const float alpha = span > 0.000001F ? (time - first.timeSeconds) / span : 0.0F;

  TransformComponent result;
  result.position = glm::mix(first.transform.position, second.transform.position, alpha);
  result.rotation = glm::mix(first.transform.rotation, second.transform.rotation, alpha);
  result.scale = glm::mix(first.transform.scale, second.transform.scale, alpha);
  return result;
}

void AnimationSystem::update(AnimationPlayer& player, TransformComponent& target,
                             float deltaSeconds) const {
  if (!player.playing || !player.clip || player.clip->empty()) return;
  player.timeSeconds += std::max(0.0F, deltaSeconds) * player.playbackSpeed;
  const float clipDuration = player.clip->duration();
  if (!player.looping && player.timeSeconds >= clipDuration) {
    player.timeSeconds = clipDuration;
    player.playing = false;
  }
  target = player.clip->sample(player.timeSeconds, player.looping);
}

} // namespace rage
