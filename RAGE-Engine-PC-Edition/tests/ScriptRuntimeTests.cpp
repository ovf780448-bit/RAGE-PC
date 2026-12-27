#include "scene/Scene.hpp"
#include "scripting/ScriptSystem.hpp"

#include <cassert>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

int main() {
  namespace fs=std::filesystem;
  const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path folder=fs::temp_directory_path()/("RAGE_LuaTests_"+std::to_string(stamp));
  try {
    fs::create_directories(folder);
    const fs::path scriptPath=folder/"movement.lua";
    {
      std::ofstream script(scriptPath);
      script << "function on_create()\n"
                "  local x,y,z = rage.entity.get_position()\n"
                "  rage.entity.set_position(x + 1.0, y, z)\n"
                "  local sx,sy,sz = rage.entity.get_scale()\n"
                "  rage.entity.set_scale(sx * 2.0, sy, sz)\n"
                "  rage.entity.set_visible(false)\n"
                "  rage.entity.apply_impulse(2.0, 0.0, 0.0)\n"
                "  local found = rage.scene.find_by_name(rage.entity.get_name())\n"
                "  assert(found ~= nil and rage.scene.exists(found))\n"
                "  assert(rage.entity.get_id() ~= nil)\n"
                "  local spawned = rage.scene.create_entity('Runtime Spawn')\n"
                "  assert(spawned ~= nil and rage.scene.exists(spawned))\n"
                "  assert(rage.scene.find_by_name('Runtime Spawn') == spawned)\n"
                "  assert(rage.scene.destroy_entity(spawned))\n"
                "  assert(not rage.scene.exists(spawned))\n"
                "  assert(rage.input.key_down(rage.input.KEY_W) == false)\n"
                "  assert(rage.time.frame_index() == 0 and rage.time.elapsed_seconds() == 0)\n"
                "  assert(rage.math.lerp(0.0, 10.0, 0.5) == 5.0)\n"
                "  rage.log('INFO', 'Gameplay API initialized')\n"
                "  assert(rage.math.clamp(5.0, 0.0, 1.0) == 1.0)\n"
                "  rage.sky.use_time_palette(false)\n"
                "  rage.sky.set_zenith_color('#00BFFF', 0.0)\n"
                "  rage.sky.set_horizon_color('#DFECF7')\n"
                "  rage.sky.set_conditions(120.0, 0.7, 0.2)\n"
                "  rage.sky.set_location(-3.0, -60.0)\n"
                "  rage.sky.use_local_time(false)\n"
                "  rage.sky.set_time(12, 30)\n"
                "  rage.sky.schedule_local('23:59', '#93B4D7', 2.0)\n"
                "end\n"
                "function on_update(dt)\n"
                "  rage.entity.translate(dt, 0, 0)\n"
                "end\n"
                "function on_destroy()\n"
                "  rage.entity.translate(10, 0, 0)\n"
                "end\n";
    }

    rage::Scene scene;
    auto& entity=scene.createEntity("Scripted Entity",rage::EntityKind::Empty);
    const auto entityId=entity.id;
    entity.script.emplace();
    entity.script->assetPath=scriptPath.string();
    entity.script->enabled=true;
    entity.rigidBody.emplace();

    rage::ScriptSystem scripts;
    scripts.synchronize(scene);
    const rage::ScriptStatus* status=scripts.status(entityId);
    if(!status || !status->running || !status->enabled)
      throw std::runtime_error(status?status->lastError:"Lua script wasn't loaded.");
    if(std::abs(scene.findEntity(entityId)->transform.position.x-1.0F)>1.0e-4F)
      throw std::runtime_error("Lua on_create did not update its entity.");
    if (scripts.logs().empty() || scripts.logs().back().message != "Gameplay API initialized")
      throw std::runtime_error("Lua log messages were not captured for the script console.");
    if(std::abs(scene.findEntity(entityId)->transform.scale.x-2.0F)>1.0e-4F ||
       scene.findEntity(entityId)->visible)
      throw std::runtime_error("Lua scale or visibility API failed.");
    if(std::abs(scene.findEntity(entityId)->rigidBody->velocity.x-2.0F)>1.0e-4F)
      throw std::runtime_error("Lua Rigidbody impulse API failed.");
    const auto& sky = scene.skySettings();
    if (sky.useTimePalette || sky.useLocalTime ||
        glm::length(sky.zenithColorSrgb - rage::render::srgbHexColor(0x00BFFFU)) > 1.0e-4F ||
        glm::length(sky.horizonColorSrgb - rage::render::srgbHexColor(0xDFECF7U)) > 1.0e-4F ||
        std::abs(sky.altitudeMeters - 120.0F) > 1.0e-4F ||
        std::abs(sky.relativeHumidity - 0.7F) > 1.0e-4F ||
        std::abs(sky.aerosolPollution - 0.2F) > 1.0e-4F ||
        std::abs(sky.latitudeDegrees + 3.0F) > 1.0e-4F ||
        std::abs(sky.longitudeDegrees + 60.0F) > 1.0e-4F ||
        std::abs(sky.timeOfDayHours - 12.5F) > 1.0e-4F) {
      throw std::runtime_error("Lua sky controls did not update scene atmosphere.");
    }

    scripts.update(0.25F,scene);
    if(std::abs(scene.findEntity(entityId)->transform.position.x-1.25F)>1.0e-4F)
      throw std::runtime_error("Lua on_update did not receive delta time.");

    auto* scriptedEntity = scene.findEntity(entityId);
    if (!scriptedEntity || !scriptedEntity->script)
      throw std::runtime_error("Scripted entity disappeared after Lua scene mutations.");
    scriptedEntity->script->enabled = false;
    scripts.synchronize(scene);
    scripts.update(0.25F,scene);
    if(std::abs(scene.findEntity(entityId)->transform.position.x-1.25F)>1.0e-4F)
      throw std::runtime_error("Disabled Lua component still updated.");

    scriptedEntity = scene.findEntity(entityId);
    if (!scriptedEntity || !scriptedEntity->script)
      throw std::runtime_error("Scripted entity disappeared before Lua re-enable.");
    scriptedEntity->script->enabled = true;
    scripts.synchronize(scene);
    scripts.update(0.25F,scene);
    if(std::abs(scene.findEntity(entityId)->transform.position.x-1.50F)>1.0e-4F)
      throw std::runtime_error("Re-enabled Lua component did not resume.");

    scripts.reset();
    if (scripts.scriptCount() != 0U)
      throw std::runtime_error("Reset did not detach every runtime script.");
    if(std::abs(scene.findEntity(entityId)->transform.position.x-11.50F)>1.0e-4F)
      throw std::runtime_error("Lua on_destroy did not run during runtime reset.");

    // Lua behaviours have isolated states; the event queue is their gameplay message bus.
    if (auto* original = scene.findEntity(entityId)) original->script.reset();

    const fs::path eventListenerPath = folder / "event_listener.lua";
    const fs::path eventObserverPath = folder / "event_observer.lua";
    const fs::path eventSenderPath = folder / "event_sender.lua";

    rage::Entity& targetCreated = scene.createEntity("Remote Target", rage::EntityKind::Empty);
    const std::uint64_t targetId = targetCreated.id;
    targetCreated.rigidBody.emplace();
    targetCreated.rigidBody->mass = 2.0F;

    rage::Entity& listenerCreated = scene.createEntity("Event Listener", rage::EntityKind::Empty);
    const std::uint64_t listenerId = listenerCreated.id;
    rage::Entity& observerCreated = scene.createEntity("Event Observer", rage::EntityKind::Empty);
    const std::uint64_t observerId = observerCreated.id;
    rage::Entity& senderCreated = scene.createEntity("Event Sender", rage::EntityKind::Empty);
    const std::uint64_t senderId = senderCreated.id;

    {
      std::ofstream script(eventListenerPath);
      script << "function on_event(name, payload, sourceId)\n"
                "  if name == 'rage.test.signal' then\n"
                "    assert(payload == true)\n"
             << "    assert(sourceId == " << senderId << ")\n"
                "    rage.entity.translate(5.0, 0.0, 0.0)\n"
                "    assert(rage.events.emit('rage.test.reply', 'door unlocked'))\n"
                "  end\n"
                "end\n";
    }
    {
      std::ofstream script(eventObserverPath);
      script << "function on_event(name, payload, sourceId)\n"
                "  if name == 'rage.test.reply' then\n"
                "    assert(payload == 'door unlocked')\n"
             << "    assert(sourceId == " << listenerId << ")\n"
                "    rage.entity.translate(7.0, 0.0, 0.0)\n"
                "  end\n"
                "end\n";
    }
    {
      std::ofstream script(eventSenderPath);
      script << "function on_create()\n"
             << "  rage.entity.set_position(" << targetId << ", 3.0, 4.0, 5.0)\n"
             << "  rage.entity.translate(" << targetId << ", 1.0, 0.0, 0.0)\n"
             << "  local x, y, z = rage.entity.get_position(" << targetId << ")\n"
                "  assert(x == 4.0 and y == 4.0 and z == 5.0)\n"
             << "  rage.entity.set_rotation(" << targetId << ", 0.0, 90.0, 0.0)\n"
             << "  local rx, ry, rz = rage.entity.get_rotation(" << targetId << ")\n"
                "  assert(rx == 0.0 and ry == 90.0 and rz == 0.0)\n"
             << "  rage.entity.set_scale(" << targetId << ", 2.0, 3.0, 4.0)\n"
             << "  local sx, sy, sz = rage.entity.get_scale(" << targetId << ")\n"
                "  assert(sx == 2.0 and sy == 3.0 and sz == 4.0)\n"
             << "  rage.entity.set_visible(" << targetId << ", false)\n"
             << "  assert(not rage.entity.get_visible(" << targetId << "))\n"
             << "  rage.entity.set_name(" << targetId << ", 'Remote Target Renamed')\n"
             << "  assert(rage.entity.get_name(" << targetId << ") == 'Remote Target Renamed')\n"
             << "  rage.entity.set_velocity(" << targetId << ", 1.0, 2.0, 3.0)\n"
             << "  rage.entity.apply_impulse(" << targetId << ", 2.0, 0.0, 0.0)\n"
             << "  local vx, vy, vz = rage.entity.get_velocity(" << targetId << ")\n"
                "  assert(vx == 2.0 and vy == 2.0 and vz == 3.0)\n"
                "  assert(rage.events.emit('rage.test.signal', true))\n"
                "  local accepted = 0\n"
                "  for index = 1, 300 do\n"
                "    if rage.events.emit('rage.test.flood', index) then\n"
                "      accepted = accepted + 1\n"
                "    else\n"
                "      break\n"
                "    end\n"
                "  end\n"
                "  assert(accepted == 255)\n"
                "end\n";
    }

    scene.findEntity(listenerId)->script.emplace();
    scene.findEntity(listenerId)->script->assetPath = eventListenerPath.string();
    scene.findEntity(observerId)->script.emplace();
    scene.findEntity(observerId)->script->assetPath = eventObserverPath.string();
    scene.findEntity(senderId)->script.emplace();
    scene.findEntity(senderId)->script->assetPath = eventSenderPath.string();

    scripts.synchronize(scene);
    for (const std::uint64_t id : {listenerId, observerId, senderId}) {
      const rage::ScriptStatus* eventStatus = scripts.status(id);
      if (!eventStatus || !eventStatus->running || !eventStatus->enabled) {
        throw std::runtime_error(eventStatus ? eventStatus->lastError :
                                 "A Lua event behaviour did not load.");
      }
    }

    const rage::Entity* remoteTargetAfterCreate = scene.findEntity(targetId);
    if (!remoteTargetAfterCreate ||
        std::abs(remoteTargetAfterCreate->transform.position.x - 4.0F) > 1.0e-4F ||
        remoteTargetAfterCreate->visible ||
        remoteTargetAfterCreate->name != "Remote Target Renamed" ||
        !remoteTargetAfterCreate->rigidBody ||
        glm::length(remoteTargetAfterCreate->rigidBody->velocity - glm::vec3(2.0F,2.0F,3.0F)) > 1.0e-4F) {
      throw std::runtime_error("Lua cross-entity transform, visibility, name or Rigidbody API failed.");
    }

    scripts.update(0.016F, scene);
    const rage::Entity* listenerAfterSignal = scene.findEntity(listenerId);
    const rage::Entity* observerBeforeReply = scene.findEntity(observerId);
    if (!listenerAfterSignal || !observerBeforeReply ||
        std::abs(listenerAfterSignal->transform.position.x - 5.0F) > 1.0e-4F ||
        std::abs(observerBeforeReply->transform.position.x) > 1.0e-4F) {
      throw std::runtime_error("Lua event delivery or next-tick deferral failed.");
    }

    scripts.update(0.016F, scene);
    const rage::Entity* observerAfterReply = scene.findEntity(observerId);
    if (!observerAfterReply ||
        std::abs(observerAfterReply->transform.position.x - 7.0F) > 1.0e-4F) {
      throw std::runtime_error("Lua-to-Lua reply event was not delivered on the next update.");
    }

    scripts.reset();
    for (const std::uint64_t id : {listenerId, observerId, senderId}) {
      if (auto* eventEntity = scene.findEntity(id)) eventEntity->script.reset();
    }

    const fs::path sandboxPath=folder/"sandbox.lua";
    {
      std::ofstream script(sandboxPath);
      script << "os.execute('echo forbidden')\n";
    }
    std::string error;
    if(scripts.loadLua(entityId,sandboxPath,scene,&error))
      throw std::runtime_error("Restricted Lua environment exposed os.execute.");

    const fs::path memoryPath=folder/"memory.lua";
    {
      std::ofstream script(memoryPath);
      script << "local huge = string.rep('x', 20 * 1024 * 1024)\n";
    }
    if(scripts.loadLua(entityId,memoryPath,scene,&error))
      throw std::runtime_error("Lua per-script memory budget was not enforced.");

    // A destruction callback may destroy its own entity. Reset must not keep
    // an entity reference alive across that Lua callback.
    const fs::path destroySelfPath=folder/"destroy_self.lua";
    {
      std::ofstream script(destroySelfPath);
      script << "function on_destroy()\n"
                "  local id = rage.entity.get_id()\n"
                "  assert(rage.scene.destroy_entity(id))\n"
                "end\n";
    }
    rage::Entity& destroySelfEntity=scene.createEntity("Destroy Self",rage::EntityKind::Empty);
    const std::uint64_t destroySelfId=destroySelfEntity.id;
    destroySelfEntity.script.emplace();
    destroySelfEntity.script->assetPath=destroySelfPath.string();
    destroySelfEntity.script->enabled=true;
    scripts.synchronize(scene);
    if(!scripts.status(destroySelfId) || !scripts.status(destroySelfId)->running)
      throw std::runtime_error("Self-destruction test script did not start.");
    scripts.reset();
    if(scripts.scriptCount()!=0U || scene.findEntity(destroySelfId)!=nullptr)
      throw std::runtime_error("Runtime reset failed when on_destroy destroyed its own entity.");

    fs::remove_all(folder);
    std::cout << "Lua 5.4 runtime tests passed: lifecycle, entity API, enable/disable, restricted libraries and memory budget.\n";
    return 0;
  } catch(const std::exception& exception) {
    std::error_code ignored;
    fs::remove_all(folder,ignored);
    std::cerr << "Lua runtime test failed: " << exception.what() << '\n';
    return 1;
  }
}
