#include "render/RenderGraph.hpp"

#include <algorithm>
#include <exception>
#include <functional>
#include <queue>
#include <unordered_map>
#include <utility>

namespace rage {

bool RenderGraph::declareExternalResource(std::string name) {
  if (name.empty()) return false;
  externalResources_.insert(std::move(name));
  compiled_ = false;
  return true;
}

bool RenderGraph::addPass(RenderPass pass) {
  if (pass.name.empty()) return false;
  if (std::any_of(passes_.begin(), passes_.end(),
                  [&pass](const RenderPass& existing) {
                    return existing.name == pass.name;
                  })) {
    return false;
  }
  for (const auto& use : pass.resources) {
    if (use.resource.empty()) return false;
  }
  passes_.push_back(std::move(pass));
  compiled_ = false;
  return true;
}

bool RenderGraph::compile(std::string* error) {
  compiledOrder_.clear();
  executionOrderNames_.clear();
  compiled_ = false;

  const auto fail = [error](const std::string& message) {
    if (error) *error = message;
    return false;
  };

  const std::size_t count = passes_.size();
  std::unordered_map<std::string, std::size_t> passIndices;
  passIndices.reserve(count);
  for (std::size_t index = 0; index < count; ++index) {
    passIndices.emplace(passes_[index].name, index);
  }

  std::vector<std::unordered_set<std::size_t>> edges(count);
  std::vector<std::size_t> indegree(count, 0);
  const auto addEdge = [&edges, &indegree](std::size_t from, std::size_t to) {
    if (from == to) return;
    if (edges[from].insert(to).second) ++indegree[to];
  };

  for (std::size_t index = 0; index < count; ++index) {
    for (const auto& dependency : passes_[index].dependsOn) {
      const auto found = passIndices.find(dependency);
      if (found == passIndices.end()) {
        return fail("Render pass '" + passes_[index].name +
                    "' depends on unknown pass '" + dependency + "'.");
      }
      addEdge(found->second, index);
    }
  }

  struct ResourceState {
    bool external{false};
    std::size_t lastWriter{static_cast<std::size_t>(-1)};
    std::vector<std::size_t> readers;
  };

  std::unordered_map<std::string, ResourceState> resources;
  resources.reserve(externalResources_.size() + count * 2U);
  for (const auto& external : externalResources_) {
    resources[external].external = true;
  }

  for (std::size_t passIndex = 0; passIndex < count; ++passIndex) {
    std::unordered_map<std::string, RenderResourceAccess> mergedUses;
    for (const auto& use : passes_[passIndex].resources) {
      const auto found = mergedUses.find(use.resource);
      if (found == mergedUses.end()) {
        mergedUses.emplace(use.resource, use.access);
      } else if (found->second != use.access) {
        found->second = RenderResourceAccess::ReadWrite;
      }
    }

    for (const auto& [resourceName, access] : mergedUses) {
      auto& state = resources[resourceName];
      const bool reads = access == RenderResourceAccess::Read ||
                         access == RenderResourceAccess::ReadWrite;
      const bool writes = access == RenderResourceAccess::Write ||
                          access == RenderResourceAccess::ReadWrite;

      if (reads) {
        if (state.lastWriter != static_cast<std::size_t>(-1)) {
          addEdge(state.lastWriter, passIndex);
        } else if (!state.external) {
          return fail("Render pass '" + passes_[passIndex].name +
                      "' reads resource '" + resourceName +
                      "' before it is produced or imported.");
        }
      }

      if (writes) {
        if (state.lastWriter != static_cast<std::size_t>(-1)) {
          addEdge(state.lastWriter, passIndex);
        }
        for (const auto reader : state.readers) addEdge(reader, passIndex);
        state.readers.clear();
        state.lastWriter = passIndex;
        state.external = false;
      } else {
        state.readers.push_back(passIndex);
      }
    }
  }

  std::priority_queue<std::size_t, std::vector<std::size_t>, std::greater<>> ready;
  for (std::size_t index = 0; index < count; ++index) {
    if (indegree[index] == 0) ready.push(index);
  }

  while (!ready.empty()) {
    const auto next = ready.top();
    ready.pop();
    compiledOrder_.push_back(next);
    executionOrderNames_.push_back(passes_[next].name);
    for (const auto dependent : edges[next]) {
      if (--indegree[dependent] == 0) ready.push(dependent);
    }
  }

  if (compiledOrder_.size() != count) {
    compiledOrder_.clear();
    executionOrderNames_.clear();
    return fail("Render graph contains a dependency cycle.");
  }

  compiled_ = true;
  if (error) error->clear();
  return true;
}

bool RenderGraph::execute(std::string* error) const {
  if (!compiled_) {
    if (error) *error = "Render graph must compile successfully before execution.";
    return false;
  }

  for (const auto index : compiledOrder_) {
    const auto& pass = passes_[index];
    try {
      if (pass.execute && !pass.execute()) {
        if (error) *error = "Render pass '" + pass.name + "' reported failure.";
        return false;
      }
    } catch (const std::exception& exception) {
      if (error) *error = "Render pass '" + pass.name + "' threw: " + exception.what();
      return false;
    } catch (...) {
      if (error) *error = "Render pass '" + pass.name + "' threw an unknown exception.";
      return false;
    }
  }

  if (error) error->clear();
  return true;
}

void RenderGraph::clear() {
  externalResources_.clear();
  passes_.clear();
  compiledOrder_.clear();
  executionOrderNames_.clear();
  compiled_ = false;
}

} // namespace rage
