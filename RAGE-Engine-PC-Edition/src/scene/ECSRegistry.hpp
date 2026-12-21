#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <typeindex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rage {

using EcsEntity = std::uint32_t;

class ECSRegistry final {
  struct IComponentPool {
    virtual ~IComponentPool() = default;
    virtual void erase(EcsEntity entity) = 0;
  };

  template <class Component>
  struct ComponentPool final : IComponentPool {
    std::unordered_map<EcsEntity, Component> values;
    void erase(EcsEntity entity) override { values.erase(entity); }
  };

public:
  EcsEntity create() {
    const EcsEntity id = nextEntity_++;
    alive_.insert(id);
    return id;
  }

  bool destroy(EcsEntity entity) {
    if (alive_.erase(entity) == 0) return false;
    for (auto& [type, pool] : pools_) {
      (void)type;
      pool->erase(entity);
    }
    return true;
  }

  [[nodiscard]] bool alive(EcsEntity entity) const noexcept {
    return alive_.contains(entity);
  }

  template <class Component, class... Args>
  Component& emplace(EcsEntity entity, Args&&... args) {
    requireAlive(entity);
    auto& values = pool<Component>().values;
    const auto [it, inserted] = values.try_emplace(entity, std::forward<Args>(args)...);
    if (!inserted) throw std::logic_error("Entity already has this component.");
    return it->second;
  }

  template <class Component>
  [[nodiscard]] bool has(EcsEntity entity) const {
    const auto foundPool = pools_.find(std::type_index(typeid(Component)));
    if (foundPool == pools_.end()) return false;
    const auto* typed = static_cast<const ComponentPool<Component>*>(foundPool->second.get());
    return typed->values.contains(entity);
  }

  template <class Component>
  Component* get(EcsEntity entity) {
    auto* typed = findPool<Component>();
    if (!typed) return nullptr;
    const auto found = typed->values.find(entity);
    return found == typed->values.end() ? nullptr : &found->second;
  }

  template <class Component>
  const Component* get(EcsEntity entity) const {
    const auto* typed = findPool<Component>();
    if (!typed) return nullptr;
    const auto found = typed->values.find(entity);
    return found == typed->values.end() ? nullptr : &found->second;
  }

  template <class Component>
  bool remove(EcsEntity entity) {
    auto* typed = findPool<Component>();
    return typed && typed->values.erase(entity) > 0;
  }

  template <class Component>
  [[nodiscard]] std::vector<EcsEntity> view() const {
    std::vector<EcsEntity> result;
    const auto* typed = findPool<Component>();
    if (!typed) return result;
    result.reserve(typed->values.size());
    for (const auto& [entity, component] : typed->values) {
      (void)component;
      if (alive(entity)) result.push_back(entity);
    }
    std::sort(result.begin(), result.end());
    return result;
  }

  template <class First, class Second>
  [[nodiscard]] std::vector<EcsEntity> view() const {
    std::vector<EcsEntity> result;
    const auto* first = findPool<First>();
    const auto* second = findPool<Second>();
    if (!first || !second) return result;
    result.reserve((std::min)(first->values.size(), second->values.size()));
    for (const auto& [entity, component] : first->values) {
      (void)component;
      if (alive(entity) && second->values.contains(entity)) result.push_back(entity);
    }
    std::sort(result.begin(), result.end());
    return result;
  }

  [[nodiscard]] std::size_t entityCount() const noexcept { return alive_.size(); }
  void clear() {
    pools_.clear();
    alive_.clear();
    nextEntity_ = 1;
  }

private:
  void requireAlive(EcsEntity entity) const {
    if (!alive(entity)) throw std::invalid_argument("ECS component operation used an invalid entity.");
  }

  template <class Component>
  ComponentPool<Component>& pool() {
    const std::type_index key(typeid(Component));
    auto found = pools_.find(key);
    if (found == pools_.end()) {
      auto created = std::make_unique<ComponentPool<Component>>();
      auto* result = created.get();
      pools_.emplace(key, std::move(created));
      return *result;
    }
    return *static_cast<ComponentPool<Component>*>(found->second.get());
  }

  template <class Component>
  ComponentPool<Component>* findPool() {
    const auto found = pools_.find(std::type_index(typeid(Component)));
    return found == pools_.end() ? nullptr : static_cast<ComponentPool<Component>*>(found->second.get());
  }

  template <class Component>
  const ComponentPool<Component>* findPool() const {
    const auto found = pools_.find(std::type_index(typeid(Component)));
    return found == pools_.end() ? nullptr : static_cast<const ComponentPool<Component>*>(found->second.get());
  }

  EcsEntity nextEntity_{1};
  std::unordered_set<EcsEntity> alive_;
  std::unordered_map<std::type_index, std::unique_ptr<IComponentPool>> pools_;
};

} // namespace rage
