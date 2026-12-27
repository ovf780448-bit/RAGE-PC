#pragma once
#include "editor/EditorLayer.hpp"
#include "core/JobSystem.hpp"
#include "core/Time.hpp"
#include "debug/Profiler.hpp"
#include "debug/CrashReporter.hpp"
#include "audio/AudioSystem.hpp"
#include "physics/PhysicsWorld.hpp"
#include "scripting/ScriptSystem.hpp"
#include "platform/InputSystem.hpp"
#include "resources/ResourceManager.hpp"
#include <unordered_map>
#include "platform/Window.hpp"
#include "render/VulkanContext.hpp"
#include "scene/Scene.hpp"
namespace rage {
class Engine final {
public:
 Engine()=default; ~Engine();
 Engine(const Engine&)=delete; Engine& operator=(const Engine&)=delete;
 bool initialize(); void run(); void shutdown();
 void resetSimulationState();
private:
 Window window_;
 VulkanContext graphics_;
 EditorLayer editor_;
 Scene scene_;
 FrameClock clock_;
 InputSystem input_;
 JobSystem jobs_{2};
 PhysicsWorld physics_;
 ScriptSystem scripts_;
 ResourceManager resources_;
 AudioSystem audio_;
 CrashReporter crashReporter_;
 std::unordered_map<std::uint64_t, PhysicsBodyHandle> physicsBodies_;
 Profiler profiler_;
 bool initialized_{false};
};
} // namespace rage
