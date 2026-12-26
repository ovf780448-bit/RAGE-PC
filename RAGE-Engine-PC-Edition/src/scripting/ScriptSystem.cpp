#include "scripting/ScriptSystem.hpp"
#include "scene/Scene.hpp"
#include "render/SkySettings.hpp"
#include "platform/InputSystem.hpp"

extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <utility>

namespace rage {
struct ScriptSystem::LuaContext {
  Scene* scene{nullptr};
  ScriptSystem* owner{nullptr};
  const InputSystem* input{nullptr};
  std::uint64_t entityId{0};
  float deltaSeconds{0.0F};
  float elapsedSeconds{0.0F};
  std::uint64_t frameIndex{0};
  std::size_t allocatedBytes{0};
  std::size_t memoryLimitBytes{16U * 1024U * 1024U};
  struct LocalSkySchedule {
    int minuteOfDay{0};
    glm::vec3 colorSrgb{0.0F};
    float transitionSeconds{0.0F};
    int lastTriggeredDateKey{-1};
    int lastObservedDateKey{0};
    int lastObservedMinute{0};
  };
  std::vector<LocalSkySchedule> localSkySchedules;
};

ScriptSystem::Entry::Entry() = default;
ScriptSystem::Entry::~Entry() = default;
ScriptSystem::Entry::Entry(Entry&&) noexcept = default;
ScriptSystem::Entry& ScriptSystem::Entry::operator=(Entry&&) noexcept = default;

namespace {
constexpr int kLuaInstructionBudget = 100000;
char kLuaContextRegistryKey = 0;

void* luaMemoryAllocator(void* userData, void* pointer,
                          std::size_t oldSize, std::size_t newSize) {
  auto* context = static_cast<ScriptSystem::LuaContext*>(userData);
  if (!context) return nullptr;
  const std::size_t accountedOld = pointer ? oldSize : 0U;
  if (newSize == 0U) {
    if (pointer) {
      std::free(pointer);
      context->allocatedBytes -= std::min(context->allocatedBytes, accountedOld);
    }
    return nullptr;
  }
  const std::size_t current = context->allocatedBytes -
    std::min(context->allocatedBytes, accountedOld);
  if (newSize > context->memoryLimitBytes ||
      current > context->memoryLimitBytes - newSize) return nullptr;
  void* resized = std::realloc(pointer, newSize);
  if (!resized) return nullptr;
  context->allocatedBytes = current + newSize;
  return resized;
}

ScriptSystem::LuaContext* contextFor(lua_State* state) {
  lua_pushlightuserdata(state, &kLuaContextRegistryKey);
  lua_rawget(state, LUA_REGISTRYINDEX);
  auto* context = static_cast<ScriptSystem::LuaContext*>(lua_touserdata(state, -1));
  lua_pop(state, 1);
  return context;
}

Entity* resolveScriptEntity(lua_State* state, ScriptSystem::LuaContext* context,
                           int valueArgumentCount, int& firstValueArgument) {
  if (!context || !context->scene) {
    luaL_error(state, "No active RAGE scene context.");
    return nullptr;
  }

  const int argumentCount = lua_gettop(state);
  std::uint64_t targetId = context->entityId;
  if (argumentCount == valueArgumentCount) {
    firstValueArgument = 1;
  } else if (argumentCount == valueArgumentCount + 1) {
    const lua_Integer rawId = luaL_checkinteger(state, 1);
    if (rawId <= 0) {
      luaL_argerror(state, 1, "entity ID must be a positive integer");
      return nullptr;
    }
    targetId = static_cast<std::uint64_t>(rawId);
    firstValueArgument = 2;
  } else {
    luaL_error(state, "expected %d value arguments, optionally preceded by an entity ID",
               valueArgumentCount);
    return nullptr;
  }

  Entity* entity = context->scene->findEntity(targetId);
  if (!entity) {
    luaL_error(state, "RAGE entity %llu no longer exists.",
               static_cast<unsigned long long>(targetId));
    return nullptr;
  }
  return entity;
}

int luaEntityGetPosition(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  const Entity* entity = resolveScriptEntity(state, context, 0, first);
  if (!entity) return 0;
  lua_pushnumber(state, entity->transform.position.x);
  lua_pushnumber(state, entity->transform.position.y);
  lua_pushnumber(state, entity->transform.position.z);
  return 3;
}

int luaEntitySetPosition(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  Entity* entity = resolveScriptEntity(state, context, 3, first);
  if (!entity) return 0;
  entity->transform.position = {
    static_cast<float>(luaL_checknumber(state, first)),
    static_cast<float>(luaL_checknumber(state, first + 1)),
    static_cast<float>(luaL_checknumber(state, first + 2))
  };
  return 0;
}

int luaEntityTranslate(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  Entity* entity = resolveScriptEntity(state, context, 3, first);
  if (!entity) return 0;
  entity->transform.position += glm::vec3{
    static_cast<float>(luaL_checknumber(state, first)),
    static_cast<float>(luaL_checknumber(state, first + 1)),
    static_cast<float>(luaL_checknumber(state, first + 2))
  };
  return 0;
}

int luaEntityGetRotation(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  const Entity* entity = resolveScriptEntity(state, context, 0, first);
  if (!entity) return 0;
  lua_pushnumber(state, entity->transform.rotation.x);
  lua_pushnumber(state, entity->transform.rotation.y);
  lua_pushnumber(state, entity->transform.rotation.z);
  return 3;
}

int luaEntitySetRotation(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  Entity* entity = resolveScriptEntity(state, context, 3, first);
  if (!entity) return 0;
  entity->transform.rotation = {
    static_cast<float>(luaL_checknumber(state, first)),
    static_cast<float>(luaL_checknumber(state, first + 1)),
    static_cast<float>(luaL_checknumber(state, first + 2))
  };
  return 0;
}

int luaEntitySetScale(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  Entity* entity = resolveScriptEntity(state, context, 3, first);
  if (!entity) return 0;
  entity->transform.scale = glm::max(glm::vec3{
    static_cast<float>(luaL_checknumber(state, first)),
    static_cast<float>(luaL_checknumber(state, first + 1)),
    static_cast<float>(luaL_checknumber(state, first + 2))
  }, glm::vec3(0.001F));
  return 0;
}

int luaEntityGetScale(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  const Entity* entity = resolveScriptEntity(state, context, 0, first);
  if (!entity) return 0;
  lua_pushnumber(state, entity->transform.scale.x);
  lua_pushnumber(state, entity->transform.scale.y);
  lua_pushnumber(state, entity->transform.scale.z);
  return 3;
}

int luaEntitySetVisible(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  Entity* entity = resolveScriptEntity(state, context, 1, first);
  if (!entity) return 0;
  entity->visible = lua_toboolean(state, first) != 0;
  return 0;
}

int luaEntityGetVisible(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  const Entity* entity = resolveScriptEntity(state, context, 0, first);
  if (!entity) return 0;
  lua_pushboolean(state, entity->visible);
  return 1;
}

int luaEntitySetName(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  Entity* entity = resolveScriptEntity(state, context, 1, first);
  if (!entity) return 0;
  std::size_t length = 0;
  const char* name = luaL_checklstring(state, first, &length);
  if (length == 0 || length > 256U) {
    return luaL_argerror(state, first, "entity name must contain 1 to 256 bytes");
  }
  entity->name.assign(name, length);
  return 0;
}

int luaEntityGetName(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  const Entity* entity = resolveScriptEntity(state, context, 0, first);
  if (!entity) return 0;
  lua_pushlstring(state, entity->name.data(), entity->name.size());
  return 1;
}

int luaEntityGetVelocity(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  const Entity* entity = resolveScriptEntity(state, context, 0, first);
  if (!entity) return 0;
  if (!entity->rigidBody)
    return luaL_error(state, "RAGE entity needs a Rigidbody component to read velocity.");
  lua_pushnumber(state, entity->rigidBody->velocity.x);
  lua_pushnumber(state, entity->rigidBody->velocity.y);
  lua_pushnumber(state, entity->rigidBody->velocity.z);
  return 3;
}

int luaEntitySetVelocity(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  Entity* entity = resolveScriptEntity(state, context, 3, first);
  if (!entity) return 0;
  if (!entity->rigidBody)
    return luaL_error(state, "RAGE entity needs a Rigidbody component to set velocity.");
  entity->rigidBody->velocity = {
    static_cast<float>(luaL_checknumber(state, first)),
    static_cast<float>(luaL_checknumber(state, first + 1)),
    static_cast<float>(luaL_checknumber(state, first + 2))
  };
  return 0;
}

int luaEntityApplyImpulse(lua_State* state) {
  auto* context = contextFor(state);
  int first = 1;
  Entity* entity = resolveScriptEntity(state, context, 3, first);
  if (!entity) return 0;
  if (!entity->rigidBody)
    return luaL_error(state, "RAGE entity needs a Rigidbody component to receive impulses.");
  const glm::vec3 impulse{
    static_cast<float>(luaL_checknumber(state, first)),
    static_cast<float>(luaL_checknumber(state, first + 1)),
    static_cast<float>(luaL_checknumber(state, first + 2))
  };
  if (entity->rigidBody->dynamic) {
    const float inverseMass = 1.0F / std::max(entity->rigidBody->mass, 0.001F);
    entity->rigidBody->velocity += impulse * inverseMass;
  }
  return 0;
}

int luaSceneFindByName(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  std::size_t length = 0;
  const char* name = luaL_checklstring(state, 1, &length);
  for (const auto& entity : context->scene->entities()) {
    if (entity.name.size() == length &&
        std::equal(entity.name.begin(), entity.name.end(), name)) {
      lua_pushinteger(state, static_cast<lua_Integer>(entity.id));
      return 1;
    }
  }
  lua_pushnil(state);
  return 1;
}

int luaSceneExists(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  const auto id = static_cast<std::uint64_t>(luaL_checkinteger(state, 1));
  lua_pushboolean(state, context->scene->findEntity(id) != nullptr);
  return 1;
}


int luaEntityGetId(lua_State* state) {
  auto* context = contextFor(state);
  if (!context) return luaL_error(state, "No active RAGE script context.");
  lua_pushinteger(state, static_cast<lua_Integer>(context->entityId));
  return 1;
}

int luaInputKeyDown(lua_State* state) {
  auto* context = contextFor(state);
  const lua_Integer key = luaL_checkinteger(state, 1);
  if (key < 0 || key > GLFW_KEY_LAST) return luaL_argerror(state, 1, "invalid GLFW key code");
  lua_pushboolean(state, context && context->input && context->input->keyDown(static_cast<int>(key)));
  return 1;
}
int luaInputKeyPressed(lua_State* state) {
  auto* context = contextFor(state);
  const lua_Integer key = luaL_checkinteger(state, 1);
  if (key < 0 || key > GLFW_KEY_LAST) return luaL_argerror(state, 1, "invalid GLFW key code");
  lua_pushboolean(state, context && context->input && context->input->keyPressed(static_cast<int>(key)));
  return 1;
}
int luaInputKeyReleased(lua_State* state) {
  auto* context = contextFor(state);
  const lua_Integer key = luaL_checkinteger(state, 1);
  if (key < 0 || key > GLFW_KEY_LAST) return luaL_argerror(state, 1, "invalid GLFW key code");
  lua_pushboolean(state, context && context->input && context->input->keyReleased(static_cast<int>(key)));
  return 1;
}
int luaInputMouseDown(lua_State* state) {
  auto* context = contextFor(state);
  const lua_Integer button = luaL_checkinteger(state, 1);
  if (button < 0 || button > GLFW_MOUSE_BUTTON_LAST) return luaL_argerror(state, 1, "invalid mouse button");
  lua_pushboolean(state, context && context->input && context->input->mouseDown(static_cast<int>(button)));
  return 1;
}
int luaInputMousePressed(lua_State* state) {
  auto* context = contextFor(state);
  const lua_Integer button = luaL_checkinteger(state, 1);
  if (button < 0 || button > GLFW_MOUSE_BUTTON_LAST) return luaL_argerror(state, 1, "invalid mouse button");
  lua_pushboolean(state, context && context->input && context->input->mousePressed(static_cast<int>(button)));
  return 1;
}
int luaInputMouseReleased(lua_State* state) {
  auto* context = contextFor(state);
  const lua_Integer button = luaL_checkinteger(state, 1);
  if (button < 0 || button > GLFW_MOUSE_BUTTON_LAST) return luaL_argerror(state, 1, "invalid mouse button");
  lua_pushboolean(state, context && context->input && context->input->mouseReleased(static_cast<int>(button)));
  return 1;
}
int luaInputMousePosition(lua_State* state) {
  auto* context = contextFor(state);
  lua_pushnumber(state, context && context->input ? context->input->mouseX() : 0.0);
  lua_pushnumber(state, context && context->input ? context->input->mouseY() : 0.0);
  return 2;
}
int luaInputGamepadConnected(lua_State* state) {
  auto* context = contextFor(state);
  lua_pushboolean(state, context && context->input && context->input->gamepadConnected());
  return 1;
}
int luaInputGamepadButtonDown(lua_State* state) {
  auto* context = contextFor(state);
  const lua_Integer button = luaL_checkinteger(state, 1);
  if (button < 0 || button > GLFW_GAMEPAD_BUTTON_LAST) return luaL_argerror(state, 1, "invalid gamepad button");
  lua_pushboolean(state, context && context->input && context->input->gamepadButtonDown(static_cast<int>(button)));
  return 1;
}
int luaInputGamepadAxis(lua_State* state) {
  auto* context = contextFor(state);
  const lua_Integer axis = luaL_checkinteger(state, 1);
  if (axis < 0 || axis > GLFW_GAMEPAD_AXIS_LAST) return luaL_argerror(state, 1, "invalid gamepad axis");
  lua_pushnumber(state, context && context->input ? context->input->gamepadAxis(static_cast<int>(axis)) : 0.0F);
  return 1;
}
int luaTimeElapsedSeconds(lua_State* state) {
  auto* context = contextFor(state);
  lua_pushnumber(state, context ? context->elapsedSeconds : 0.0F);
  return 1;
}
int luaTimeFrameIndex(lua_State* state) {
  auto* context = contextFor(state);
  lua_pushinteger(state, context ? static_cast<lua_Integer>(context->frameIndex) : 0);
  return 1;
}
int luaSceneCreateEntity(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  std::size_t length = 0;
  const char* name = luaL_checklstring(state, 1, &length);
  if (length == 0 || length > 256U) return luaL_argerror(state, 1, "entity name must contain 1 to 256 bytes");
  Entity& entity = context->scene->createEntity(std::string(name, length), EntityKind::Empty);
  lua_pushinteger(state, static_cast<lua_Integer>(entity.id));
  return 1;
}
int luaSceneDestroyEntity(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  const lua_Integer id = luaL_checkinteger(state, 1);
  lua_pushboolean(state, id > 0 && context->scene->destroyEntity(static_cast<std::uint64_t>(id)));
  return 1;
}
int luaMathLerp(lua_State* state) {
  const float a = static_cast<float>(luaL_checknumber(state, 1));
  const float b = static_cast<float>(luaL_checknumber(state, 2));
  const float t = static_cast<float>(luaL_checknumber(state, 3));
  lua_pushnumber(state, a + (b - a) * std::clamp(t, 0.0F, 1.0F));
  return 1;
}

int luaMathClamp(lua_State* state) {
  const float value = static_cast<float>(luaL_checknumber(state, 1));
  const float minimum = static_cast<float>(luaL_checknumber(state, 2));
  const float maximum = static_cast<float>(luaL_checknumber(state, 3));
  if (minimum > maximum) return luaL_error(state, "rage.math.clamp minimum must not exceed maximum.");
  lua_pushnumber(state, std::clamp(value, minimum, maximum));
  return 1;
}

int luaSkySetZenithColor(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  std::size_t length = 0;
  const char* hex = luaL_checklstring(state, 1, &length);
  glm::vec3 color{0.0F};
  if (!render::parseSrgbHexColor(std::string_view(hex, length), color))
    return luaL_error(state, "rage.sky.set_zenith_color expects #RRGGBB.");
  const float duration = lua_gettop(state) >= 2
    ? static_cast<float>(luaL_checknumber(state, 2)) : 0.0F;
  auto& sky = context->scene->skySettings();
  const auto solar = render::solarPositionForSky(sky, render::readLocalClock());
  sky.setZenithColorAtPaletteHour(color, duration, solar.solarTimeHours);
  return 0;
}

int luaSkySetHorizonColor(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  std::size_t length = 0;
  const char* hex = luaL_checklstring(state, 1, &length);
  glm::vec3 color{0.0F};
  if (!render::parseSrgbHexColor(std::string_view(hex, length), color))
    return luaL_error(state, "rage.sky.set_horizon_color expects #RRGGBB.");
  context->scene->skySettings().setHorizonColor(color);
  return 0;
}

int luaSkySetConditions(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  auto& sky = context->scene->skySettings();
  sky.altitudeMeters = static_cast<float>(luaL_checknumber(state, 1));
  sky.relativeHumidity = static_cast<float>(luaL_checknumber(state, 2));
  sky.aerosolPollution = static_cast<float>(luaL_checknumber(state, 3));
  sky = render::sanitizeSkySettings(sky);
  return 0;
}

int luaSkySetLocation(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  auto& sky = context->scene->skySettings();
  sky.latitudeDegrees = static_cast<float>(luaL_checknumber(state, 1));
  sky.longitudeDegrees = static_cast<float>(luaL_checknumber(state, 2));
  sky = render::sanitizeSkySettings(sky);
  return 0;
}

int luaSkyUseTimePalette(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  context->scene->skySettings().useTimePalette = lua_toboolean(state, 1) != 0;
  return 0;
}

int luaSkyUseLocalTime(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  auto& sky = context->scene->skySettings();
  const bool useLocalTime = lua_toboolean(state, 1) != 0;
  if (!useLocalTime && sky.useLocalTime) {
    // Preserve civil clock semantics when switching into manual mode.
    sky.timeOfDayHours = render::readLocalClock().hourOfDay;
  }
  sky.useLocalTime = useLocalTime;
  return 0;
}

int luaSkySetTime(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  const int hour = static_cast<int>(luaL_checkinteger(state, 1));
  const int minute = static_cast<int>(luaL_checkinteger(state, 2));
  if (hour < 0 || hour > 23 || minute < 0 || minute > 59)
    return luaL_error(state, "rage.sky.set_time expects hour 0-23 and minute 0-59.");
  auto& sky = context->scene->skySettings();
  sky.useLocalTime = false;
  sky.timeOfDayHours = static_cast<float>(hour) + static_cast<float>(minute) / 60.0F;
  return 0;
}

int luaSkyScheduleLocal(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  std::size_t timeLength = 0;
  const char* timeText = luaL_checklstring(state, 1, &timeLength);
  int minuteOfDay = 0;
  if (!render::parseLocalTimeOfDay(std::string_view(timeText, timeLength), minuteOfDay))
    return luaL_error(state, "rage.sky.schedule_local expects local HH:MM.");
  std::size_t colorLength = 0;
  const char* colorText = luaL_checklstring(state, 2, &colorLength);
  glm::vec3 color{0.0F};
  if (!render::parseSrgbHexColor(std::string_view(colorText, colorLength), color))
    return luaL_error(state, "rage.sky.schedule_local expects #RRGGBB.");
  const float duration = lua_gettop(state) >= 3
    ? static_cast<float>(luaL_checknumber(state, 3)) : 0.0F;
  const auto now = render::readLocalClock();
  const float safeDuration = std::isfinite(duration)
    ? std::clamp(duration, 0.0F, 86400.0F) : 0.0F;
  const auto existing = std::find_if(
    context->localSkySchedules.begin(), context->localSkySchedules.end(),
    [minuteOfDay](const auto& schedule) { return schedule.minuteOfDay == minuteOfDay; });
  if (existing != context->localSkySchedules.end()) {
    existing->colorSrgb = color;
    existing->transitionSeconds = safeDuration;
    existing->lastObservedDateKey = now.dateKey;
    existing->lastObservedMinute = now.minuteOfDay;
    return 0;
  }
  constexpr std::size_t kMaximumLocalSkySchedulesPerScript = 32U;
  if (context->localSkySchedules.size() >= kMaximumLocalSkySchedulesPerScript) {
    return luaL_error(state, "A Lua script may register at most 32 distinct local sky schedules.");
  }
  ScriptSystem::LuaContext::LocalSkySchedule schedule;
  schedule.minuteOfDay = minuteOfDay;
  schedule.colorSrgb = color;
  schedule.transitionSeconds = safeDuration;
  schedule.lastObservedDateKey = now.dateKey;
  schedule.lastObservedMinute = now.minuteOfDay;
  context->localSkySchedules.push_back(schedule);
  return 0;
}

void tickLocalSkySchedules(ScriptSystem::LuaContext& context,
                           const render::LocalClockReading& now, Scene& scene) {
  for (auto& schedule : context.localSkySchedules) {
    const bool due = render::localTimeCrossed(
      schedule.lastObservedDateKey, schedule.lastObservedMinute,
      now.dateKey, now.minuteOfDay, schedule.minuteOfDay);
    if (due && schedule.lastTriggeredDateKey != now.dateKey) {
      auto& sky = scene.skySettings();
      const auto solar = render::solarPositionForSky(sky, now);
      sky.setZenithColorAtPaletteHour(
        schedule.colorSrgb, schedule.transitionSeconds, solar.solarTimeHours);
      schedule.lastTriggeredDateKey = now.dateKey;
    }
    schedule.lastObservedDateKey = now.dateKey;
    schedule.lastObservedMinute = now.minuteOfDay;
  }
}

int luaEntityGetName(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->scene) return luaL_error(state, "No active RAGE scene context.");
  const Entity* entity = context->scene->findEntity(context->entityId);
  if (!entity) return luaL_error(state, "The script's entity no longer exists.");
  lua_pushlstring(state, entity->name.data(), entity->name.size());
  return 1;
}

int luaGetDeltaTime(lua_State* state) {
  auto* context = contextFor(state);
  lua_pushnumber(state, context ? context->deltaSeconds : 0.0F);
  return 1;
}

int luaRageLog(lua_State* state) {
  auto* context = contextFor(state);
  std::string level = "INFO";
  int valueIndex = 1;
  if (lua_gettop(state) >= 2 && lua_isstring(state, 1)) {
    const char* requestedLevel = lua_tostring(state, 1);
    if (requestedLevel) level = requestedLevel;
    valueIndex = 2;
  }
  std::size_t length = 0;
  const char* message = luaL_tolstring(state, valueIndex, &length);
  if (context && context->owner) {
    context->owner->writeLog(context->entityId, std::move(level),
      std::string(message ? message : "", length));
  }
  lua_pop(state, 1);
  return 0;
}

int luaEventsEmit(lua_State* state) {
  auto* context = contextFor(state);
  if (!context || !context->owner) return luaL_error(state, "No active RAGE script event context.");

  std::size_t nameLength = 0;
  const char* name = luaL_checklstring(state, 1, &nameLength);
  if (nameLength == 0U || nameLength > 128U)
    return luaL_argerror(state, 1, "event name must contain 1 to 128 bytes");

  ScriptEventPayload payload{};
  if (lua_gettop(state) >= 2 && !lua_isnil(state, 2)) {
    switch (lua_type(state, 2)) {
      case LUA_TBOOLEAN:
        payload = lua_toboolean(state, 2) != 0;
        break;
      case LUA_TNUMBER: {
        const double number = lua_tonumber(state, 2);
        if (!std::isfinite(number))
          return luaL_argerror(state, 2, "event number payload must be finite");
        payload = number;
        break;
      }
      case LUA_TSTRING: {
        std::size_t payloadLength = 0;
        const char* value = lua_tolstring(state, 2, &payloadLength);
        if (payloadLength > 1024U)
          return luaL_argerror(state, 2, "event string payload is limited to 1024 bytes");
        payload = std::string(value ? value : "", payloadLength);
        break;
      }
      default:
        return luaL_argerror(state, 2, "payload must be nil, boolean, number, or string");
    }
  }

  const bool queued = context->owner->emitEvent(
    context->entityId, std::string(name, nameLength), std::move(payload));
  lua_pushboolean(state, queued);
  return 1;
}

void luaInstructionLimit(lua_State* state, lua_Debug*) {
  luaL_error(state, "RAGE Lua instruction budget exceeded (%d instructions).",
             kLuaInstructionBudget);
}

void registerRageApi(lua_State* state, ScriptSystem::LuaContext* context) {
  lua_pushlightuserdata(state, &kLuaContextRegistryKey);
  lua_pushlightuserdata(state, context);
  lua_rawset(state, LUA_REGISTRYINDEX);

  lua_newtable(state);
  lua_pushcfunction(state, luaGetDeltaTime);
  lua_setfield(state, -2, "delta_time");
  lua_pushcfunction(state, luaRageLog);
  lua_setfield(state, -2, "log");

  lua_newtable(state);
  lua_pushcfunction(state, luaEntityGetId);
  lua_setfield(state, -2, "get_id");
  lua_pushcfunction(state, luaEntityGetPosition);
  lua_setfield(state, -2, "get_position");
  lua_pushcfunction(state, luaEntitySetPosition);
  lua_setfield(state, -2, "set_position");
  lua_pushcfunction(state, luaEntityTranslate);
  lua_setfield(state, -2, "translate");
  lua_pushcfunction(state, luaEntityGetRotation);
  lua_setfield(state, -2, "get_rotation");
  lua_pushcfunction(state, luaEntitySetRotation);
  lua_setfield(state, -2, "set_rotation");
  lua_pushcfunction(state, luaEntitySetScale);
  lua_setfield(state, -2, "set_scale");
  lua_pushcfunction(state, luaEntityGetName);
  lua_setfield(state, -2, "get_name");
  lua_pushcfunction(state, luaEntityGetScale);
  lua_setfield(state, -2, "get_scale");
  lua_pushcfunction(state, luaEntitySetVisible);
  lua_setfield(state, -2, "set_visible");
  lua_pushcfunction(state, luaEntityGetVisible);
  lua_setfield(state, -2, "get_visible");
  lua_pushcfunction(state, luaEntitySetName);
  lua_setfield(state, -2, "set_name");
  lua_pushcfunction(state, luaEntityGetVelocity);
  lua_setfield(state, -2, "get_velocity");
  lua_pushcfunction(state, luaEntitySetVelocity);
  lua_setfield(state, -2, "set_velocity");
  lua_pushcfunction(state, luaEntityApplyImpulse);
  lua_setfield(state, -2, "apply_impulse");
  lua_setfield(state, -2, "entity");

  lua_newtable(state);
  lua_pushcfunction(state, luaSceneFindByName);
  lua_setfield(state, -2, "find_by_name");
  lua_pushcfunction(state, luaSceneExists);
  lua_setfield(state, -2, "exists");
  lua_pushcfunction(state, luaSceneCreateEntity);
  lua_setfield(state, -2, "create_entity");
  lua_pushcfunction(state, luaSceneDestroyEntity);
  lua_setfield(state, -2, "destroy_entity");
  lua_setfield(state, -2, "scene");

  lua_newtable(state);
  lua_pushcfunction(state, luaEventsEmit);
  lua_setfield(state, -2, "emit");
  lua_setfield(state, -2, "events");

  lua_newtable(state);
  lua_pushcfunction(state, luaMathClamp);
  lua_setfield(state, -2, "clamp");
  lua_pushcfunction(state, luaMathLerp);
  lua_setfield(state, -2, "lerp");
  lua_setfield(state, -2, "math");

  lua_newtable(state);
  lua_pushcfunction(state, luaInputKeyDown);
  lua_setfield(state, -2, "key_down");
  lua_pushcfunction(state, luaInputKeyPressed);
  lua_setfield(state, -2, "key_pressed");
  lua_pushcfunction(state, luaInputKeyReleased);
  lua_setfield(state, -2, "key_released");
  lua_pushcfunction(state, luaInputMouseDown);
  lua_setfield(state, -2, "mouse_down");
  lua_pushcfunction(state, luaInputMousePressed);
  lua_setfield(state, -2, "mouse_pressed");
  lua_pushcfunction(state, luaInputMouseReleased);
  lua_setfield(state, -2, "mouse_released");
  lua_pushcfunction(state, luaInputMousePosition);
  lua_setfield(state, -2, "mouse_position");
  lua_pushcfunction(state, luaInputGamepadConnected);
  lua_setfield(state, -2, "gamepad_connected");
  lua_pushcfunction(state, luaInputGamepadButtonDown);
  lua_setfield(state, -2, "gamepad_button_down");
  lua_pushcfunction(state, luaInputGamepadAxis);
  lua_setfield(state, -2, "gamepad_axis");
  const std::pair<const char*, int> keyConstants[] = {
    {"KEY_SPACE", GLFW_KEY_SPACE}, {"KEY_ESCAPE", GLFW_KEY_ESCAPE},
    {"KEY_ENTER", GLFW_KEY_ENTER}, {"KEY_TAB", GLFW_KEY_TAB},
    {"KEY_LEFT_SHIFT", GLFW_KEY_LEFT_SHIFT}, {"KEY_LEFT_CONTROL", GLFW_KEY_LEFT_CONTROL},
    {"KEY_W", GLFW_KEY_W}, {"KEY_A", GLFW_KEY_A}, {"KEY_S", GLFW_KEY_S}, {"KEY_D", GLFW_KEY_D},
    {"KEY_Q", GLFW_KEY_Q}, {"KEY_E", GLFW_KEY_E},
    {"KEY_UP", GLFW_KEY_UP}, {"KEY_DOWN", GLFW_KEY_DOWN},
    {"KEY_LEFT", GLFW_KEY_LEFT}, {"KEY_RIGHT", GLFW_KEY_RIGHT}
  };
  for (const auto& [name, value] : keyConstants) {
    lua_pushinteger(state, value);
    lua_setfield(state, -2, name);
  }
  lua_pushinteger(state, GLFW_MOUSE_BUTTON_LEFT);
  lua_setfield(state, -2, "MOUSE_LEFT");
  lua_pushinteger(state, GLFW_MOUSE_BUTTON_RIGHT);
  lua_setfield(state, -2, "MOUSE_RIGHT");
  lua_pushinteger(state, GLFW_MOUSE_BUTTON_MIDDLE);
  lua_setfield(state, -2, "MOUSE_MIDDLE");
  lua_setfield(state, -2, "input");

  lua_newtable(state);
  lua_pushcfunction(state, luaGetDeltaTime);
  lua_setfield(state, -2, "delta_time");
  lua_pushcfunction(state, luaTimeElapsedSeconds);
  lua_setfield(state, -2, "elapsed_seconds");
  lua_pushcfunction(state, luaTimeFrameIndex);
  lua_setfield(state, -2, "frame_index");
  lua_setfield(state, -2, "time");

  lua_newtable(state);
  lua_pushcfunction(state, luaSkySetZenithColor);
  lua_setfield(state, -2, "set_zenith_color");
  lua_pushcfunction(state, luaSkySetHorizonColor);
  lua_setfield(state, -2, "set_horizon_color");
  lua_pushcfunction(state, luaSkySetConditions);
  lua_setfield(state, -2, "set_conditions");
  lua_pushcfunction(state, luaSkySetLocation);
  lua_setfield(state, -2, "set_location");
  lua_pushcfunction(state, luaSkyUseTimePalette);
  lua_setfield(state, -2, "use_time_palette");
  lua_pushcfunction(state, luaSkyUseLocalTime);
  lua_setfield(state, -2, "use_local_time");
  lua_pushcfunction(state, luaSkySetTime);
  lua_setfield(state, -2, "set_time");
  lua_pushcfunction(state, luaSkyScheduleLocal);
  lua_setfield(state, -2, "schedule_local");
  lua_setfield(state, -2, "sky");

  lua_setglobal(state, "rage");
}

void restrictLuaLibraries(lua_State* state) {
  luaL_openlibs(state);
  for (const char* name : {"io", "os", "package", "debug", "coroutine"}) {
    lua_pushnil(state);
    lua_setglobal(state, name);
  }
  for (const char* name : {"dofile", "loadfile", "load", "require", "collectgarbage"}) {
    lua_pushnil(state);
    lua_setglobal(state, name);
  }
}
}

ScriptSystem::~ScriptSystem() {
  for (auto& [entityId, entry] : scripts_) {
    (void)entityId;
    if (entry.lua && entry.context) executeLuaCallback(entry, "on_destroy", 0.0F, entry.context->scene);
    closeLua(entry);
    if (entry.native) {
      try { entry.native->onDestroy(); } catch (...) {}
    }
  }
}

void ScriptSystem::writeLog(std::uint64_t entityId, std::string level, std::string message) {
  constexpr std::size_t kMaximumLogEntries = 500U;
  constexpr std::size_t kMaximumMessageBytes = 4096U;
  if (message.size() > kMaximumMessageBytes) {
    message.resize(kMaximumMessageBytes);
    message += " ... [truncated]";
  }
  if (logs_.size() >= kMaximumLogEntries) logs_.erase(logs_.begin());
  logs_.push_back({nextLogSequence_++, entityId, std::move(level), std::move(message)});
}

void ScriptSystem::setError(Entry& entry, std::string error) {
  entry.status.enabled = false;
  entry.status.running = false;
  entry.status.lastError = std::move(error);
  writeLog(entry.status.entityId, "ERROR", entry.status.lastError);
}

bool ScriptSystem::emitEvent(std::uint64_t sourceEntityId, std::string name,
                             ScriptEventPayload payload) {
  constexpr std::size_t kMaximumQueuedEvents = 256U;
  if (name.empty() || name.size() > 128U) return false;
  if (const auto* text = std::get_if<std::string>(&payload);
      text && text->size() > 1024U) return false;
  if (const auto* number = std::get_if<double>(&payload);
      number && !std::isfinite(*number)) return false;

  if (pendingEvents_.size() >= kMaximumQueuedEvents) {
    if (!eventQueueOverflowLogged_) {
      writeLog(sourceEntityId, "WARN",
               "Script event queue is full (256 events); additional events were dropped.");
      eventQueueOverflowLogged_ = true;
    }
    return false;
  }

  pendingEvents_.push_back({sourceEntityId, std::move(name), std::move(payload)});
  return true;
}

void ScriptSystem::closeLua(Entry& entry) noexcept {
  if (entry.lua) lua_close(entry.lua);
  entry.lua = nullptr;
  entry.context.reset();
}

bool ScriptSystem::attach(std::uint64_t entityId, std::string name,
                          std::unique_ptr<NativeScript> script) {
  if (entityId == 0 || !script || scripts_.contains(entityId)) return false;
  Entry entry;
  entry.status.entityId = entityId;
  entry.status.name = name.empty() ? "Native Script" : std::move(name);
  entry.native = std::move(script);
  try {
    entry.native->onCreate();
    entry.status.running = true;
  } catch (const std::exception& error) {
    setError(entry, error.what());
  } catch (...) {
    setError(entry, "Script onCreate threw an unknown exception.");
  }
  scripts_.emplace(entityId, std::move(entry));
  return true;
}

bool ScriptSystem::loadLua(std::uint64_t entityId, const std::filesystem::path& path,
                           Scene& scene, std::string* error) {
  if (entityId == 0 || !std::filesystem::is_regular_file(path)) {
    if (error) *error = "Lua script file does not exist.";
    return false;
  }
  Entry candidate;
  candidate.status.entityId = entityId;
  candidate.status.name = path.stem().string();
  candidate.status.assetPath = std::filesystem::absolute(path).lexically_normal().string();
  candidate.context = std::make_unique<LuaContext>();
  candidate.context->scene = &scene;
  candidate.context->owner = this;
  candidate.context->input = input_;
  candidate.context->entityId = entityId;
  candidate.lua = lua_newstate(luaMemoryAllocator, candidate.context.get());
  if (!candidate.lua) {
    if (error) *error = "Could not allocate a Lua state.";
    return false;
  }

  restrictLuaLibraries(candidate.lua);
  registerRageApi(candidate.lua, candidate.context.get());

  if (luaL_loadfile(candidate.lua, candidate.status.assetPath.c_str()) != LUA_OK) {
    const char* message = lua_tostring(candidate.lua, -1);
    if (error) *error = message ? message : "Unknown Lua compile/load error.";
    closeLua(candidate);
    return false;
  }
  lua_sethook(candidate.lua, luaInstructionLimit, LUA_MASKCOUNT, kLuaInstructionBudget);
  if (lua_pcall(candidate.lua, 0, 0, 0) != LUA_OK) {
    const char* message = lua_tostring(candidate.lua, -1);
    if (error) *error = message ? message : "Unknown Lua initialization error.";
    closeLua(candidate);
    return false;
  }
  candidate.context->deltaSeconds = 0.0F;
  if (!executeLuaCallback(candidate, "on_create", 0.0F, &scene)) {
    if (error) *error = candidate.status.lastError;
    closeLua(candidate);
    return false;
  }
  candidate.status.running = true;
  candidate.status.enabled = true;
  candidate.componentEnabled = true;
  std::error_code timeError;
  candidate.lastWriteTime = std::filesystem::last_write_time(path, timeError);
  candidate.hasTimestamp = !timeError;

  const auto previous = scripts_.find(entityId);
  if (previous != scripts_.end()) {
    if (previous->second.lua && previous->second.context)
      executeLuaCallback(previous->second, "on_destroy", 0.0F, previous->second.context->scene);
    closeLua(previous->second);
    if (previous->second.native) {
      try { previous->second.native->onDestroy(); } catch (...) {}
    }
    scripts_.erase(previous);
  }
  scripts_.emplace(entityId, std::move(candidate));
  if (error) error->clear();
  return true;
}

bool ScriptSystem::reloadLua(std::uint64_t entityId, Scene& scene, std::string* error) {
  const auto found = scripts_.find(entityId);
  if (found == scripts_.end() || found->second.status.assetPath.empty()) {
    if (error) *error = "Entity has no Lua script to reload.";
    return false;
  }
  const std::filesystem::path path = found->second.status.assetPath;
  const bool wasEnabled = found->second.componentEnabled;
  if (!loadLua(entityId, path, scene, error)) return false;
  if (!wasEnabled) setEnabled(entityId, false);
  return true;
}

bool ScriptSystem::setEnabled(std::uint64_t entityId, bool enabled) {
  const auto found = scripts_.find(entityId);
  if (found == scripts_.end()) return false;
  found->second.componentEnabled = enabled;
  found->second.status.enabled = enabled;
  if (enabled) found->second.status.lastError.clear();
  return true;
}

bool ScriptSystem::detach(std::uint64_t entityId) {
  const auto found = scripts_.find(entityId);
  if (found == scripts_.end()) return false;
  if (found->second.lua && found->second.context)
    executeLuaCallback(found->second, "on_destroy", 0.0F, found->second.context->scene);
  closeLua(found->second);
  if (found->second.native) {
    try { found->second.native->onDestroy(); } catch (...) {}
  }
  scripts_.erase(found);
  return true;
}

void ScriptSystem::reset() {
  std::vector<std::uint64_t> entityIds;
  entityIds.reserve(scripts_.size());
  for (const auto& [entityId, entry] : scripts_) {
    (void)entry;
    entityIds.push_back(entityId);
  }
  for (const std::uint64_t entityId : entityIds) detach(entityId);
  pendingEvents_.clear();
  eventQueueOverflowLogged_ = false;
  input_ = nullptr;
}

void ScriptSystem::synchronize(Scene& scene, const InputSystem* input) {
  input_ = input;
  std::vector<std::uint64_t> remove;
  for (const auto& [entityId, entry] : scripts_) {
    if (!entry.status.assetPath.empty()) {
      const Entity* entity = scene.findEntity(entityId);
      if (!entity || !entity->script) remove.push_back(entityId);
    }
  }
  for (const auto id : remove) detach(id);

  // Script callbacks may create or destroy scene entities. Iterate a stable ID
  // snapshot and resolve each entity again after callbacks instead of retaining
  // references/iterators into Scene::entities() across Lua execution.
  std::vector<std::uint64_t> scriptedEntityIds;
  scriptedEntityIds.reserve(scene.entities().size());
  for (const auto& entity : scene.entities()) {
    if (entity.script && !entity.script->assetPath.empty()) {
      scriptedEntityIds.push_back(entity.id);
    }
  }

  for (const std::uint64_t entityId : scriptedEntityIds) {
    const Entity* entity = scene.findEntity(entityId);
    if (!entity || !entity->script || entity->script->assetPath.empty()) continue;

    // Copy component values before executing Lua: on_create can mutate the
    // scene vector, including destroying this entity.
    const std::string assetPath = entity->script->assetPath;
    const bool componentEnabled = entity->script->enabled;
    const std::filesystem::path scriptPath = std::filesystem::u8path(assetPath);
    const auto found = scripts_.find(entityId);
    std::error_code timeError;
    const auto timestamp = std::filesystem::last_write_time(scriptPath, timeError);
    const std::string normalizedPath =
      std::filesystem::absolute(scriptPath).lexically_normal().string();
    const bool pathChanged = found == scripts_.end() ||
      found->second.status.assetPath != normalizedPath;
    const bool changedOnDisk = found != scripts_.end() && !timeError &&
      found->second.hasTimestamp && timestamp != found->second.lastWriteTime;
    const bool fileAppeared = found != scripts_.end() && !found->second.hasTimestamp && !timeError;

    if (pathChanged || changedOnDisk || fileAppeared) {
      std::string error;
      if (!loadLua(entityId, scriptPath, scene, &error)) {
        auto& entry = scripts_[entityId];
        entry.status.entityId = entityId;
        entry.status.name = scriptPath.stem().string();
        entry.status.assetPath = normalizedPath;
        entry.componentEnabled = componentEnabled;
        entry.lastWriteTime = timestamp;
        entry.hasTimestamp = !timeError;
        setError(entry, error);
      }
    }

    if (const auto current = scripts_.find(entityId); current != scripts_.end()) {
      if (current->second.context) current->second.context->input = input_;
      if (current->second.componentEnabled != componentEnabled) {
        setEnabled(entityId, componentEnabled);
      }
    }
  }
}

bool ScriptSystem::executeLuaCallback(Entry& entry, const char* callback,
                                      float deltaSeconds, Scene* scene) {
  if (!entry.lua || !entry.context) return false;
  entry.context->scene = scene;
  entry.context->deltaSeconds = std::clamp(deltaSeconds, 0.0F, 0.25F);
  lua_sethook(entry.lua, luaInstructionLimit, LUA_MASKCOUNT, kLuaInstructionBudget);
  lua_getglobal(entry.lua, callback);
  if (lua_isnil(entry.lua, -1)) {
    lua_pop(entry.lua, 1);
    lua_sethook(entry.lua, nullptr, 0, 0);
    return true;
  }
  if (!lua_isfunction(entry.lua, -1)) {
    lua_pop(entry.lua, 1);
    lua_sethook(entry.lua, nullptr, 0, 0);
    setError(entry, std::string("Lua callback '") + callback + "' exists but is not a function.");
    return false;
  }
  int argumentCount = 0;
  if (std::string(callback) == "on_update") {
    lua_pushnumber(entry.lua, entry.context->deltaSeconds);
    argumentCount = 1;
  }
  if (lua_pcall(entry.lua, argumentCount, 0, 0) != LUA_OK) {
    const char* message = lua_tostring(entry.lua, -1);
    setError(entry, message ? message : "Unknown Lua runtime error.");
    lua_pop(entry.lua, 1);
    lua_sethook(entry.lua, nullptr, 0, 0);
    return false;
  }
  lua_sethook(entry.lua, nullptr, 0, 0);
  return true;
}

bool ScriptSystem::executeLuaEvent(Entry& entry, const ScriptEvent& event, Scene& scene) {
  if (!entry.lua || !entry.context) return false;
  entry.context->scene = &scene;
  lua_sethook(entry.lua, luaInstructionLimit, LUA_MASKCOUNT, kLuaInstructionBudget);
  lua_getglobal(entry.lua, "on_event");
  if (lua_isnil(entry.lua, -1)) {
    lua_pop(entry.lua, 1);
    lua_sethook(entry.lua, nullptr, 0, 0);
    return true;
  }
  if (!lua_isfunction(entry.lua, -1)) {
    lua_pop(entry.lua, 1);
    lua_sethook(entry.lua, nullptr, 0, 0);
    setError(entry, "Lua callback 'on_event' exists but is not a function.");
    return false;
  }

  lua_pushlstring(entry.lua, event.name.data(), event.name.size());
  if (const auto* value = std::get_if<bool>(&event.payload)) {
    lua_pushboolean(entry.lua, *value);
  } else if (const auto* value = std::get_if<double>(&event.payload)) {
    lua_pushnumber(entry.lua, *value);
  } else if (const auto* value = std::get_if<std::string>(&event.payload)) {
    lua_pushlstring(entry.lua, value->data(), value->size());
  } else {
    lua_pushnil(entry.lua);
  }
  lua_pushinteger(entry.lua, static_cast<lua_Integer>(event.sourceEntityId));

  if (lua_pcall(entry.lua, 3, 0, 0) != LUA_OK) {
    const char* message = lua_tostring(entry.lua, -1);
    setError(entry, message ? message : "Unknown Lua event callback error.");
    lua_pop(entry.lua, 1);
    lua_sethook(entry.lua, nullptr, 0, 0);
    return false;
  }
  lua_sethook(entry.lua, nullptr, 0, 0);
  return true;
}

void ScriptSystem::dispatchEvents(Scene& scene) {
  if (pendingEvents_.empty()) return;

  // Swap before delivery so events emitted by callbacks are deferred to the next tick.
  std::vector<ScriptEvent> events;
  events.swap(pendingEvents_);
  eventQueueOverflowLogged_ = false;

  std::vector<std::uint64_t> recipients;
  recipients.reserve(scripts_.size());
  for (const auto& [entityId, entry] : scripts_) {
    if (entry.lua && entry.status.enabled) recipients.push_back(entityId);
  }

  for (const auto& event : events) {
    for (const std::uint64_t entityId : recipients) {
      const auto found = scripts_.find(entityId);
      if (found == scripts_.end() || !found->second.lua || !found->second.status.enabled) continue;
      const Entity* entity = scene.findEntity(entityId);
      if (!entity || !entity->script || !entity->script->enabled) continue;
      executeLuaEvent(found->second, event, scene);
    }
  }
}

void ScriptSystem::update(float deltaSeconds) {
  const float safeDelta = std::clamp(deltaSeconds, 0.0F, 0.25F);
  for (auto& [entityId, entry] : scripts_) {
    (void)entityId;
    if (!entry.status.enabled || !entry.native) continue;
    try {
      entry.native->onUpdate(safeDelta);
    } catch (const std::exception& error) {
      setError(entry, error.what());
    } catch (...) {
      setError(entry, "Native script onUpdate threw an unknown exception.");
    }
  }
}

void ScriptSystem::update(float deltaSeconds, Scene& scene, const InputSystem* input) {
  input_ = input;
  const float safeDelta = std::clamp(deltaSeconds, 0.0F, 0.25F);
  const auto localNow = render::readLocalClock();
  auto& sky = scene.skySettings();
  sky.advanceTransition(safeDelta);
  sky = render::sanitizeSkySettings(sky);
  dispatchEvents(scene);
  for (auto& [entityId, entry] : scripts_) {
    if (!entry.status.enabled) continue;
    if (entry.native) {
      try {
        entry.native->onUpdate(safeDelta);
      } catch (const std::exception& error) {
        setError(entry, error.what());
      } catch (...) {
        setError(entry, "Native script onUpdate threw an unknown exception.");
      }
    } else if (entry.lua) {
      if (!scene.findEntity(entityId)) continue;
      if (entry.context) {
        entry.context->input = input_;
        entry.context->elapsedSeconds += safeDelta;
        ++entry.context->frameIndex;
        tickLocalSkySchedules(*entry.context, localNow, scene);
      }
      executeLuaCallback(entry, "on_update", safeDelta, &scene);
    }
  }
}

bool ScriptSystem::contains(std::uint64_t entityId) const {
  return scripts_.contains(entityId);
}

const ScriptStatus* ScriptSystem::status(std::uint64_t entityId) const {
  const auto found = scripts_.find(entityId);
  return found == scripts_.end() ? nullptr : &found->second.status;
}

} // namespace rage
