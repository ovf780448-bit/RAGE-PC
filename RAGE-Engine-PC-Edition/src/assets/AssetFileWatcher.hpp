#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace rage {

enum class AssetFileChangeKind {
  Added,
  Modified,
  Removed,
  Renamed,
  RescanRequired
};

struct AssetFileChange {
  AssetFileChangeKind kind{AssetFileChangeKind::Modified};
  std::filesystem::path relativePath;
  std::filesystem::path previousPath;
};

// Recursive Windows directory watcher. The worker only publishes filesystem
// notifications; consumers must perform imports and UI work on their own thread.
class AssetFileWatcher final {
public:
  AssetFileWatcher() = default;
  ~AssetFileWatcher();

  AssetFileWatcher(const AssetFileWatcher&) = delete;
  AssetFileWatcher& operator=(const AssetFileWatcher&) = delete;

  bool start(const std::filesystem::path& directory,
             std::string* error = nullptr);
  void stop() noexcept;

  [[nodiscard]] bool running() const noexcept {
    return running_.load();
  }

  std::vector<AssetFileChange> poll();

private:
  void run() noexcept;
  void enqueue(AssetFileChange change);

  std::filesystem::path root_;
  void* directoryHandle_{nullptr};
  void* stopEvent_{nullptr};
  std::atomic<bool> running_{false};
  std::thread worker_;
  std::mutex queueMutex_;
  std::vector<AssetFileChange> queue_;
};

} // namespace rage
