#pragma once

#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <string>

struct lua_State;

namespace rage {
class Scene;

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
  void synchronize(Scene& scene);
  void update(float deltaSeconds);
  void update(float deltaSeconds, Scene& scene);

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
  void closeLua(Entry& entry) noexcept;
  void setError(Entry& entry, std::string error);

  std::map<std::uint64_t, Entry> scripts_;
};

} // namespace rage
