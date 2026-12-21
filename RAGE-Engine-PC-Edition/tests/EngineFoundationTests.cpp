#include "ai/NavGraph.hpp"
#include "assets/AssetCooker.hpp"
#include "scene/ECSRegistry.hpp"
#include "ui/UiSystem.hpp"
#include "animation/Animation.hpp"
#include "core/InputReplay.hpp"
#include "core/JobSystem.hpp"
#include "core/Time.hpp"
#include "debug/Profiler.hpp"
#include "localization/Localization.hpp"
#include "physics/PhysicsWorld.hpp"
#include "resources/ResourceManager.hpp"
#include "render/ViewFrustum.hpp"
#include "scripting/ScriptSystem.hpp"

#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>

namespace {

#define CHECK(condition) do { \
  if (!(condition)) { \
    std::cerr << "CHECK failed: " #condition << " at " << __FILE__ << ':' << __LINE__ << '\n'; \
    std::abort(); \
  } \
} while (false)

class CountingScript final : public rage::NativeScript {
public:
  explicit CountingScript(int& count) : count_(count) {}
  void onUpdate(float deltaSeconds) override {
    CHECK(deltaSeconds >= 0.0F);
    ++count_;
  }
private:
  int& count_;
};

struct TestPosition {
  int x{0};
};

void testEcsAndUi() {
  rage::ECSRegistry registry;
  const auto entity = registry.create();
  registry.emplace<TestPosition>(entity, TestPosition{42});
  registry.emplace<int>(entity, 9);
  CHECK(registry.has<TestPosition>(entity));
  CHECK(registry.get<TestPosition>(entity)->x == 42);
  CHECK((registry.view<TestPosition, int>().size() == 1));
  CHECK(registry.destroy(entity));
  CHECK(registry.view<TestPosition>().empty());

  rage::UiCanvas canvas;
  auto& panel = canvas.create(rage::UiElementType::Panel, "HUD");
  panel.position = {10.0F, 20.0F};
  const auto panelId = panel.id;
  auto& button = canvas.create(rage::UiElementType::Button, "Start");
  button.position = {5.0F, 5.0F};
  button.size = {80.0F, 30.0F};
  const auto buttonId = button.id;
  CHECK(canvas.setParent(buttonId, panelId));
  CHECK(canvas.hitTest({20.0F, 30.0F}) == buttonId);
  CHECK(!canvas.setParent(panelId, buttonId));
  CHECK(canvas.remove(panelId));
  CHECK(canvas.elements().empty());
}

void testAssetCooker() {
  const auto root = std::filesystem::temp_directory_path() / "rage_asset_cooker_test";
  const auto source = root / "source.bin";
  const auto sourceAssets = root / "source_assets";
  const auto output = root / "cooked";
  std::filesystem::create_directories(root);
  {
    std::ofstream file(source, std::ios::binary);
    file << "asset-data";
  }
  std::filesystem::create_directories(sourceAssets / "buffers");
  std::filesystem::create_directories(sourceAssets / "textures");
  {
    std::ofstream model(sourceAssets / "scene.gltf", std::ios::binary);
    model << "{\"asset\":{\"version\":\"2.0\"}}";
    std::ofstream buffer(sourceAssets / "buffers" / "scene.bin", std::ios::binary);
    buffer << "mesh-buffer";
    std::ofstream texture(sourceAssets / "textures" / "albedo.png", std::ios::binary);
    texture << "texture-data";
  }

  rage::AssetCooker cooker;
  rage::CookedAsset result;
  std::string error;
  CHECK(cooker.cookFile(source, output, "models/test.bin", result, &error));
  CHECK(std::filesystem::exists(result.destination));
  CHECK(result.sizeBytes == 10);
  CHECK(!cooker.cookFile(source, output, "../escape.bin", result, &error));

  rage::CookedAssetPackage package;
  CHECK(cooker.cookDirectory(sourceAssets, output, "portable/project-assets",
                             package, &error));
  CHECK(package.files.size() == 3);
  CHECK(package.totalSizeBytes > 0);
  CHECK(std::filesystem::exists(package.manifestPath));
  CHECK(std::filesystem::exists(package.destinationRoot / "buffers" / "scene.bin"));
  CHECK(std::filesystem::exists(package.destinationRoot / "textures" / "albedo.png"));
  CHECK(cooker.validatePackage(package.destinationRoot, &error));
  CHECK(!cooker.cookDirectory(sourceAssets, output, "../escape",
                              package, &error));

  const auto staleFile = package.destinationRoot / "stale.bin";
  {
    std::ofstream stale(staleFile, std::ios::binary);
    stale << "not-in-manifest";
  }
  CHECK(!cooker.validatePackage(package.destinationRoot, &error));
  CHECK(error.find("unlisted") != std::string::npos);
  CHECK(cooker.cookDirectory(sourceAssets, output, "portable/project-assets",
                             package, &error));
  CHECK(!std::filesystem::exists(staleFile));
  CHECK(cooker.validatePackage(package.destinationRoot, &error));

  {
    std::ofstream corrupt(package.destinationRoot / "textures" / "albedo.png",
                          std::ios::binary | std::ios::app);
    corrupt << "corrupted";
  }
  CHECK(!cooker.validatePackage(package.destinationRoot, &error));
  CHECK(error.find("mismatch") != std::string::npos);
  std::filesystem::remove_all(root);
}

void testViewFrustum() {
  rage::ViewFrustum frustum(glm::mat4(1.0F));
  CHECK(frustum.intersects({{0.0F, 0.0F, 0.5F}, 0.1F}));
  CHECK(!frustum.intersects({{4.0F, 0.0F, 0.5F}, 0.1F}));
  const auto bounds = rage::ViewFrustum::transformBounds(
    {-1.0F, -1.0F, -1.0F}, {1.0F, 1.0F, 1.0F},
    glm::translate(glm::mat4(1.0F), glm::vec3(0.25F, 0.0F, 0.5F)));
  CHECK(frustum.intersects(bounds));
}

void testFrameClock() {
  rage::FrameClock clock;
  const float delta = clock.tick();
  CHECK(delta >= 0.0F && delta <= 0.25F);
  CHECK(clock.frameCount() == 1);
  CHECK(clock.elapsedSeconds() >= 0.0);
}

void testJobSystem() {
  rage::JobSystem jobs(2);
  auto first = jobs.submit([](int a, int b) { return a + b; }, 19, 23);
  auto second = jobs.submit([]() { return 7 * 6; });
  CHECK(first.get() == 42);
  CHECK(second.get() == 42);
  jobs.waitIdle();
}

void testResourceManager() {
  const auto path = std::filesystem::temp_directory_path() / "rage_resource_test.bin";
  {
    std::ofstream file(path, std::ios::binary);
    const char bytes[]{'R', 'A', 'G', 'E'};
    file.write(bytes, sizeof(bytes));
  }
  rage::ResourceManager resources;
  std::string error;
  const auto loaded = resources.loadBinary(path, &error);
  CHECK(loaded && error.empty());
  CHECK(loaded->size() == 4);
  const auto cached = resources.loadBinary(path, &error);
  CHECK(cached == loaded);
  CHECK(resources.statistics().resourceCount == 1);
  CHECK(resources.release(path));
  CHECK(resources.statistics().resourceCount == 0);
  std::filesystem::remove(path);
}

void testPhysics() {
  rage::PhysicsWorld physics;
  rage::RigidBody3D body;
  body.position = {0.0F, 3.0F, 0.0F};
  body.radius = 0.5F;
  const auto handle = physics.createSphere(body);
  CHECK(handle);
  physics.step(0.5F);
  const auto* simulated = physics.body(handle);
  CHECK(simulated && simulated->position.y >= 0.49F);

  const auto hit = physics.raycast({0.0F, 5.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 10.0F);
  CHECK(hit && hit->body.id == handle.id);
  CHECK(physics.destroyBody(handle));
  CHECK(physics.bodyCount() == 0);
}

void testAnimation() {
  rage::AnimationClip clip;
  rage::TransformKeyframe start;
  start.timeSeconds = 0.0F;
  start.transform.position = {0.0F, 0.0F, 0.0F};
  rage::TransformKeyframe finish;
  finish.timeSeconds = 1.0F;
  finish.transform.position = {10.0F, 0.0F, 0.0F};
  clip.addKeyframe(start);
  clip.addKeyframe(finish);

  rage::AnimationPlayer player;
  player.clip = &clip;
  player.looping = false;
  rage::TransformComponent transform;
  rage::AnimationSystem animation;
  animation.update(player, transform, 0.5F);
  CHECK(std::abs(transform.position.x - 5.0F) < 0.001F);
  animation.update(player, transform, 1.0F);
  CHECK(!player.playing);
  CHECK(std::abs(transform.position.x - 10.0F) < 0.001F);
}

void testNavigation() {
  rage::NavGraph graph;
  const auto a = graph.addNode({0.0F, 0.0F, 0.0F});
  const auto b = graph.addNode({1.0F, 0.0F, 0.0F});
  const auto c = graph.addNode({2.0F, 0.0F, 0.0F});
  const auto disconnected = graph.addNode({10.0F, 0.0F, 0.0F});
  CHECK(graph.connect(a, b));
  CHECK(graph.connect(b, c));
  const auto path = graph.findPath(a, c);
  CHECK(path.size() == 3 && path.front() == a && path.back() == c);
  CHECK(graph.findPath(a, disconnected).empty());
}

void testScripts() {
  rage::ScriptSystem scripts;
  int updates = 0;
  CHECK(scripts.attach(10, "Test Behaviour", std::make_unique<CountingScript>(updates)));
  scripts.update(1.0F / 60.0F);
  CHECK(updates == 1);
  CHECK(scripts.status(10) && scripts.status(10)->enabled);
  CHECK(scripts.detach(10));
  CHECK(scripts.scriptCount() == 0);
}

void testLocalization() {
  rage::Localization localization;
  localization.addTranslation("en", "editor.save", "Save");
  localization.addTranslation("pt-BR", "editor.save", "Salvar");
  localization.addTranslation("en", "editor.open", "Open");
  localization.setLocale("pt-BR");
  CHECK(localization.translate("editor.save") == "Salvar");
  CHECK(localization.translate("editor.open") == "Open");
  CHECK(localization.translate("missing.key") == "missing.key");
}

void testReplayAndProfiler() {
  rage::InputReplay replay;
  rage::ReplayFrame frame;
  frame.frameIndex = 12;
  frame.deltaSeconds = 1.0F / 60.0F;
  frame.keys[GLFW_KEY_W] = 1;
  replay.beginRecording();
  replay.record(frame);
  replay.stopRecording();
  replay.beginPlayback();
  const auto* played = replay.next();
  CHECK(played && played->frameIndex == 12 && played->keys[GLFW_KEY_W] == 1);
  CHECK(replay.next() == nullptr);

  rage::Profiler profiler;
  {
    rage::ScopedProfileSample sample(profiler, "test.scope");
  }
  const auto samples = profiler.snapshot();
  CHECK(samples.size() == 1 && samples.front().calls == 1);
}

} // namespace

int main() {
  testEcsAndUi();
  testAssetCooker();
  testViewFrustum();
  testFrameClock();
  testJobSystem();
  testResourceManager();
  testPhysics();
  testAnimation();
  testNavigation();
  testScripts();
  testLocalization();
  testReplayAndProfiler();
  std::cout << "RAGE engine foundation tests passed.\\n";
  return 0;
}
