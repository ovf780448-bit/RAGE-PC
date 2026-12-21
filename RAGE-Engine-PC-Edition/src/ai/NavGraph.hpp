#pragma once

#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

namespace rage {

struct NavigationNode {
  glm::vec3 position{0.0F};
  std::vector<std::uint32_t> neighbours;
};

class NavGraph final {
public:
  std::uint32_t addNode(const glm::vec3& position);
  bool connect(std::uint32_t first, std::uint32_t second, bool bidirectional = true);
  [[nodiscard]] std::vector<std::uint32_t> findPath(
    std::uint32_t start, std::uint32_t goal) const;
  [[nodiscard]] const NavigationNode* node(std::uint32_t id) const noexcept;
  [[nodiscard]] std::size_t nodeCount() const noexcept { return nodes_.size(); }
  void clear() { nodes_.clear(); }

private:
  std::vector<NavigationNode> nodes_;
};

} // namespace rage
