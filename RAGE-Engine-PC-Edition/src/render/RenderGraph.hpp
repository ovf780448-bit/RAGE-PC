#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

namespace rage {

enum class RenderResourceAccess {
  Read,
  Write,
  ReadWrite
};

struct RenderResourceUse {
  std::string resource;
  RenderResourceAccess access{RenderResourceAccess::Read};
};

struct RenderPass {
  std::string name;
  std::vector<RenderResourceUse> resources;
  std::vector<std::string> dependsOn;
  std::function<bool()> execute;
};

class RenderGraph final {
public:
  bool declareExternalResource(std::string name);
  bool addPass(RenderPass pass);
  [[nodiscard]] bool compile(std::string* error = nullptr);
  [[nodiscard]] bool execute(std::string* error = nullptr) const;
  [[nodiscard]] const std::vector<std::string>& executionOrder() const {
    return executionOrderNames_;
  }
  void clear();

private:
  std::unordered_set<std::string> externalResources_;
  std::vector<RenderPass> passes_;
  std::vector<std::size_t> compiledOrder_;
  std::vector<std::string> executionOrderNames_;
  bool compiled_{false};
};

} // namespace rage
