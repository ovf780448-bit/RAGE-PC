#pragma once

#include "assets/AssetDatabase.hpp"
#include "assets/AssetFileWatcher.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace rage {

// Owns the active project's asset index, background scan worker and watcher.
// All database snapshots are published from tick() on the editor thread.
class AssetProjectManager final {
public:
  AssetProjectManager() = default;
  ~AssetProjectManager();

  AssetProjectManager(const AssetProjectManager&) = delete;
  AssetProjectManager& operator=(const AssetProjectManager&) = delete;

  bool openProject(const std::filesystem::path& projectRoot,
                   std::string* error = nullptr);
  void closeProject() noexcept;

  // Call once per editor frame. This drains filesystem notifications, publishes
  // completed scans and starts a debounced background scan when needed.
  void tick();
  void requestScan();

  [[nodiscard]] const AssetDatabase& database() const noexcept {
    return database_;
  }
  [[nodiscard]] const std::vector<AssetDatabaseChange>& changes() const noexcept {
    return changes_;
  }
  [[nodiscard]] const std::vector<std::filesystem::path>& affectedModelPaths() const noexcept {
    return affectedModelPaths_;
  }
  [[nodiscard]] const std::string& statusMessage() const noexcept {
    return statusMessage_;
  }
  [[nodiscard]] const std::string& watcherError() const noexcept {
    return watcherError_;
  }
  [[nodiscard]] bool isOpen() const noexcept { return projectOpen_; }
  [[nodiscard]] bool isScanning() const noexcept { return scanInProgress_; }
  [[nodiscard]] bool isWatching() const noexcept { return watcherReady_ && watcher_.running(); }
  [[nodiscard]] std::size_t pendingFileEvents() const noexcept {
    return pendingFileEvents_;
  }

private:
  struct ScanTask {
    std::filesystem::path assetRoot;
    std::filesystem::path databaseFile;
    AssetDatabase database;
    std::uint64_t projectGeneration{0};
    std::uint64_t eventRevision{0};
  };

  struct ScanResult {
    AssetDatabase database;
    std::vector<AssetDatabaseChange> changes;
    std::vector<std::filesystem::path> affectedModels;
    std::uint64_t projectGeneration{0};
    std::uint64_t eventRevision{0};
    bool success{false};
    std::string error;
  };

  void ensureWorker();
  void queueScan();
  void workerLoop();
  static std::vector<std::filesystem::path> collectAffectedModels(
      const AssetDatabase& previousDatabase,
      const AssetDatabase& currentDatabase,
      const std::vector<AssetDatabaseChange>& changes);

  AssetFileWatcher watcher_;
  AssetDatabase database_;
  std::vector<AssetDatabaseChange> changes_;
  std::vector<std::filesystem::path> affectedModelPaths_;
  std::filesystem::path assetRoot_;
  std::filesystem::path databaseFile_;
  std::string statusMessage_;
  std::string watcherError_;

  std::thread worker_;
  mutable std::mutex workerMutex_;
  std::condition_variable workerCondition_;
  std::optional<ScanTask> pendingTask_;
  std::optional<ScanResult> completedResult_;
  bool workerStopping_{false};

  bool projectOpen_{false};
  bool watcherReady_{false};
  bool scanInProgress_{false};
  bool autoScanPending_{false};
  bool scanAgain_{false};
  std::uint64_t projectGeneration_{0};
  std::uint64_t eventRevision_{0};
  std::uint64_t scanEventRevision_{0};
  std::size_t pendingFileEvents_{0};
  std::chrono::steady_clock::time_point lastFilesystemEvent_{};
};

} // namespace rage
