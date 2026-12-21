#include "ai/NavGraph.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace rage {

std::uint32_t NavGraph::addNode(const glm::vec3& position) {
  nodes_.push_back({position, {}});
  return static_cast<std::uint32_t>(nodes_.size() - 1U);
}

bool NavGraph::connect(std::uint32_t first, std::uint32_t second, bool bidirectional) {
  if (first >= nodes_.size() || second >= nodes_.size() || first == second) return false;
  auto addUnique = [](std::vector<std::uint32_t>& list, std::uint32_t value) {
    if (std::find(list.begin(), list.end(), value) == list.end()) list.push_back(value);
  };
  addUnique(nodes_[first].neighbours, second);
  if (bidirectional) addUnique(nodes_[second].neighbours, first);
  return true;
}

const NavigationNode* NavGraph::node(std::uint32_t id) const noexcept {
  return id < nodes_.size() ? &nodes_[id] : nullptr;
}

std::vector<std::uint32_t> NavGraph::findPath(std::uint32_t start, std::uint32_t goal) const {
  if (start >= nodes_.size() || goal >= nodes_.size()) return {};
  if (start == goal) return {start};

  const float infinity = std::numeric_limits<float>::infinity();
  std::vector<float> cost(nodes_.size(), infinity);
  std::vector<std::uint32_t> parent(nodes_.size(), std::numeric_limits<std::uint32_t>::max());
  std::vector<bool> closed(nodes_.size(), false);
  using QueueEntry = std::pair<float, std::uint32_t>;
  std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<>> open;

  const auto heuristic = [this, goal](std::uint32_t id) {
    return glm::length(nodes_[goal].position - nodes_[id].position);
  };
  cost[start] = 0.0F;
  open.emplace(heuristic(start), start);

  while (!open.empty()) {
    const auto current = open.top().second;
    open.pop();
    if (closed[current]) continue;
    if (current == goal) break;
    closed[current] = true;

    for (const auto neighbour : nodes_[current].neighbours) {
      if (neighbour >= nodes_.size() || closed[neighbour]) continue;
      const float tentative = cost[current] +
        glm::length(nodes_[neighbour].position - nodes_[current].position);
      if (tentative >= cost[neighbour]) continue;
      cost[neighbour] = tentative;
      parent[neighbour] = current;
      open.emplace(tentative + heuristic(neighbour), neighbour);
    }
  }

  if (!std::isfinite(cost[goal])) return {};
  std::vector<std::uint32_t> path;
  for (std::uint32_t current = goal; current != start; current = parent[current]) {
    if (current >= parent.size() || parent[current] == std::numeric_limits<std::uint32_t>::max()) return {};
    path.push_back(current);
  }
  path.push_back(start);
  std::reverse(path.begin(), path.end());
  return path;
}

} // namespace rage
