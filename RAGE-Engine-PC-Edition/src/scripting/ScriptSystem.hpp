#pragma once

#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <variant>

struct lua_State;

namespace rage {
class Scene;
class InputSystem;

struct ScriptLogEntry {
  std::uint64_t sequence{0};
  std::uint64_t entityId{0};
  std::string level;
  std::string message;
};

using ScriptEventPayload = std::variant<std::monostate, bool, double, std::string>;

struct ScriptEvent {
  std::uint64_t sourceEntityId{0};
  std::string name;
  ScriptEventPayload payload;
};

class NativeScript {
public:
  virtual ~NativeScript() = default;
  virtual void onCreate() {}
  virtual void onUpdate(float deltaSeconds) = 0;
  virtual void onDestroy() {}
};

struct ScriptStatus {
  std::uint64_t entityId{0};
  std::string name;
  std::string assetPath;
  bool enabled{true};
  bool running{false};
  std::string lastError;
};

class ScriptSystem final {
public:
  ScriptSystem() = default;
  ~ScriptSystem();
  ScriptSystem(const ScriptSystem&) = delete;
  ScriptSystem& operator=(const ScriptSystem&) = delete;

  bool attach(std::uint64_t entityId, std::string name, std::unique_ptr<NativeScript> script);
  bool loadLua(std::uint64_t entityId, const std::filesystem::path& path,
               Scene& scene, std::string* error = nullptr);
  bool reloadLua(std::uint64_t entityId, Scene& scene, std::string* error = nullptr);
  bool setEnabled(std::uint64_t entityId, bool enabled);
  bool detach(std::uint64_t entityId);
  void reset();
  void synchronize(Scene& scene, const InputSystem* input = nullptr);
  void update(float deltaSeconds);
  void update(float deltaSeconds, Scene& scene, const InputSystem* input = nullptr);
  void writeLog(std::uint64_t entityId, std::string level, std::string message);
  bool emitEvent(std::uint64_t sourceEntityId, std::string name,
                 ScriptEventPayload payload = {});
  void clearLogs() noexcept { logs_.clear(); }
  [[nodiscard]] const std::vector<ScriptLogEntry>& logs() const noexcept { return logs_; }

  [[nodiscard]] bool contains(std::uint64_t entityId) const;
  [[nodiscard]] const ScriptStatus* status(std::uint64_t entityId) const;
  [[nodiscard]] std::size_t scriptCount() const noexcept { return scripts_.size(); }

public:
  struct LuaContext;

private:
  struct Entry {
    Entry();
    ~Entry();
    Entry(Entry&&) noexcept;
    Entry& operator=(Entry&&) noexcept;
    Entry(const Entry&) = delete;
    Entry& operator=(const Entry&) = delete;

    ScriptStatus status;
    std::unique_ptr<NativeScript> native;
    lua_State* lua{nullptr};
    std::unique_ptr<LuaContext> context;
    std::filesystem::file_time_type lastWriteTime{};
    bool hasTimestamp{false};
    bool componentEnabled{true};
  };

  bool executeLuaCallback(Entry& entry, const char* callback,
                          float deltaSeconds, Scene* scene);
  bool executeLuaEvent(Entry& entry, const ScriptEvent& event, Scene& scene);
  void dispatchEvents(Scene& scene);
  void closeLua(Entry& entry) noexcept;
  void setError(Entry& entry, std::string error);

  std::map<std::uint64_t, Entry> scripts_;
  const InputSystem* input_{nullptr};
  std::vector<ScriptLogEntry> logs_;
  std::vector<ScriptEvent> pendingEvents_;
  bool eventQueueOverflowLogged_{false};
  std::uint64_t nextLogSequence_{1};
};

} // namespace rage
