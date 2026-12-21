#include "render/RenderGraph.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) throw std::runtime_error(message);
}

} // namespace

int main() {
  try {
    rage::RenderGraph graph;
    std::vector<std::string> execution;

    require(graph.declareExternalResource("swapchain"), "External resource declaration failed.");
    require(graph.addPass({
      "Opaque Geometry",
      {{"sceneColor", rage::RenderResourceAccess::Write},
       {"sceneDepth", rage::RenderResourceAccess::Write}},
      {},
      [&execution] { execution.emplace_back("geometry"); return true; }
    }), "Could not add geometry pass.");

    require(graph.addPass({
      "Post Processing",
      {{"sceneColor", rage::RenderResourceAccess::Read},
       {"sceneDepth", rage::RenderResourceAccess::Read},
       {"displayColor", rage::RenderResourceAccess::Write}},
      {},
      [&execution] { execution.emplace_back("post"); return true; }
    }), "Could not add post-process pass.");

    require(graph.addPass({
      "Editor Overlay",
      {{"displayColor", rage::RenderResourceAccess::ReadWrite}},
      {},
      [&execution] { execution.emplace_back("overlay"); return true; }
    }), "Could not add overlay pass.");

    std::string error;
    require(graph.compile(&error), "Graph compilation failed: " + error);
    require(graph.executionOrder().size() == 3, "Compiled graph has the wrong pass count.");
    require(graph.executionOrder()[0] == "Opaque Geometry" &&
            graph.executionOrder()[1] == "Post Processing" &&
            graph.executionOrder()[2] == "Editor Overlay",
            "Resource dependencies produced an incorrect pass order.");
    require(graph.execute(&error), "Graph execution failed: " + error);
    require(execution == std::vector<std::string>{"geometry", "post", "overlay"},
            "Pass callbacks did not execute in dependency order.");

    rage::RenderGraph invalidRead;
    require(invalidRead.addPass({
      "Broken Consumer", {{"missingTexture", rage::RenderResourceAccess::Read}}, {}, {}
    }), "Could not add invalid-read test pass.");
    require(!invalidRead.compile(&error),
            "A read-before-produce resource dependency should fail compilation.");

    rage::RenderGraph cycle;
    require(cycle.addPass({"A", {}, {"B"}, {}}), "Could not add cycle pass A.");
    require(cycle.addPass({"B", {}, {"A"}, {}}), "Could not add cycle pass B.");
    require(!cycle.compile(&error), "An explicit dependency cycle should fail compilation.");

    rage::RenderGraph failedPass;
    require(failedPass.addPass({"Failing Pass", {}, {}, [] { return false; }}),
            "Could not add failure test pass.");
    require(failedPass.compile(&error), "Could not compile failure test graph.");
    require(!failedPass.execute(&error), "A pass failure must propagate to the graph.");

    std::cout << "RAGE render graph tests passed.\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "RAGE render graph tests failed: " << exception.what() << '\n';
    return 1;
  }
}
