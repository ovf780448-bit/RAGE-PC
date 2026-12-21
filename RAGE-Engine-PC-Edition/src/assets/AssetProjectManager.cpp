#include "assets/AssetProjectManager.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <system_error>
#include <utility>

namespace rage {
namespace {

constexpr auto kFilesystemDebounce = std::chrono::milliseconds(650);

std::string lowerAscii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
    [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return value;
}

std::string pathKey(const std::filesystem::path& path) {
  return lowerAscii(path.lexically_normal().generic_string());
}

bool isModelPath(const std::filesystem::path& path) {
  static const std::set<std::string> extensions{
    ".3ds", ".abc", ".blend", ".dae", ".fbx", ".glb", ".gltf",
    ".obj", ".ply", ".stl", ".usd", ".usdz", ".wrl", ".x3d"
  };
  return extensions.contains(lowerAscii(path.extension().string()));
}

const AssetDatabaseEntry* findEntry(
    const AssetDatabase& database,
    const std::filesystem::path& path) {
  const auto key = pathKey(path);
  for (const auto& entry : database.entries()) {
    if (pathKey(entry.relativePath) == key) return &entry;
  }
  return nullptr;
}

std::string scanSummary(const AssetDatabase& database,
                        const std::vector<AssetDatabaseChange>& changes,
                        std::size_t affectedModels) {
  std::size_t added = 0;
  std::size_t modified = 0;
  std::size_t removed = 0;
  std::size_t moved = 0;
  for (const auto& change : changes) {
    switch (change.kind) {
      case AssetDatabaseChangeKind::Added: ++added; break;
      case AssetDatabaseChangeKind::Modified: ++modified; break;
      case AssetDatabaseChangeKind::Removed: ++removed; break;
      case AssetDatabaseChangeKind::Moved: ++moved; break;
    }
  }

  return "Asset index updated: " + std::to_string(database.entries().size()) +
    " indexed, " + std::to_string(added) + " added, " +
    std::to_string(modified) + " modified, " +
    std::to_string(removed) + " removed, " +
    std::to_string(moved) + " moved. " +
    std::to_string(database.dependencies().size()) + " dependency links, " +
    std::to_string(database.dependencyIssues().size()) + " warnings, " +
    std::to_string(affectedModels) + " model reimport candidate(s).";
}

} // namespace

AssetProjectManager::~AssetProjectManager() {
  closeProject();
  {
    std::lock_guard lock(workerMutex_);
    workerStopping_ = true;
    pendingTask_.reset();
  }
  workerCondition_.notify_all();
  if (worker_.joinable()) worker_.join();
}

void AssetProjectManager::ensureWorker() {
  if (worker_.joinable()) return;
  {
    std::lock_guard lock(workerMutex_);
    workerStopping_ = false;
  }
  worker_ = std::thread(&AssetProjectManager::workerLoop, this);
}

bool AssetProjectManager::openProject(const std::filesystem::path& projectRoot,
                                      std::string* error) {
  closeProject();

  std::error_code filesystemError;
  const auto absoluteRoot = std::filesystem::absolute(projectRoot, filesystemError);
  if (filesystemError) {
    if (error) *error = "Could not resolve project directory: " + filesystemError.message();
    return false;
  }

  const auto assets = absoluteRoot / "Assets";
  std::filesystem::create_directories(assets, filesystemError);
  if (filesystemError) {
    if (error) *error = "Could not create project Assets directory: " +
                        filesystemError.message();
    return false;
  }

  assetRoot_ = assets;
  databaseFile_ = absoluteRoot / ".rage" / "asset-database.json";
  database_ = AssetDatabase{};
  changes_.clear();
  affectedModelPaths_.clear();
  watcherError_.clear();
  pendingFileEvents_ = 0;
  eventRevision_ = 0;
  scanEventRevision_ = 0;
  autoScanPending_ = false;
  scanAgain_ = false;
  scanInProgress_ = false;
  ++projectGeneration_;
  projectOpen_ = true;

  std::error_code cacheError;
  const bool cacheExists = std::filesystem::exists(databaseFile_, cacheError);
  if (cacheError) {
    statusMessage_ = "Asset database cache could not be inspected: " +
                     cacheError.message();
  } else if (cacheExists) {
    std::string loadError;
    if (!database_.load(databaseFile_, &loadError)) {
      statusMessage_ = "Asset database cache will be rebuilt: " + loadError;
    } else {
      statusMessage_ = "Loaded project asset index.";
    }
  } else {
    statusMessage_ = "Building the initial project asset index...";
  }

  watcherReady_ = watcher_.start(assetRoot_, &watcherError_);
  if (!watcherReady_ && !watcherError_.empty()) {
    statusMessage_ += " File watching unavailable: " + watcherError_;
  }

  try {
    ensureWorker();
  } catch (const std::exception& exception) {
    projectOpen_ = false;
    watcher_.stop();
    watcherReady_ = false;
    if (error) *error = "Could not start asset indexing worker: " +
                        std::string(exception.what());
    return false;
  }

  requestScan();
  if (error) error->clear();
  return true;
}

void AssetProjectManager::closeProject() noexcept {
  watcher_.stop();
  watcherReady_ = false;
  projectOpen_ = false;
  ++projectGeneration_;
  assetRoot_.clear();
  databaseFile_.clear();
  database_ = AssetDatabase{};
  changes_.clear();
  affectedModelPaths_.clear();
  watcherError_.clear();
  statusMessage_.clear();
  pendingFileEvents_ = 0;
  eventRevision_ = 0;
  scanEventRevision_ = 0;
  autoScanPending_ = false;
  scanAgain_ = false;
  scanInProgress_ = false;

  std::lock_guard lock(workerMutex_);
  pendingTask_.reset();
  completedResult_.reset();
}

void AssetProjectManager::requestScan() {
  if (!projectOpen_) return;
  autoScanPending_ = false;
  if (scanInProgress_) {
    scanAgain_ = true;
    statusMessage_ = "A project asset scan is already running; another scan is queued.";
    return;
  }
  queueScan();
}

void AssetProjectManager::queueScan() {
  if (!projectOpen_ || scanInProgress_) return;

  ScanTask task;
  task.assetRoot = assetRoot_;
  task.databaseFile = databaseFile_;
  task.database = database_;
  task.projectGeneration = projectGeneration_;
  task.eventRevision = eventRevision_;

  {
    std::lock_guard lock(workerMutex_);
    pendingTask_ = std::move(task);
  }
  scanEventRevision_ = eventRevision_;
  scanInProgress_ = true;
  statusMessage_ = "Scanning project assets in the background...";
  workerCondition_.notify_one();
}

void AssetProjectManager::tick() {
  if (!projectOpen_) return;

  const auto filesystemChanges = watcher_.poll();
  if (!filesystemChanges.empty()) {
    pendingFileEvents_ += filesystemChanges.size();
    eventRevision_ += static_cast<std::uint64_t>(filesystemChanges.size());
    autoScanPending_ = true;
    lastFilesystemEvent_ = std::chrono::steady_clock::now();
  }

  std::optional<ScanResult> result;
  {
    std::lock_guard lock(workerMutex_);
    if (completedResult_) {
      result = std::move(completedResult_);
      completedResult_.reset();
    }
  }

  if (result && result->projectGeneration == projectGeneration_) {
    scanInProgress_ = false;
    if (result->success) {
      database_ = std::move(result->database);
      changes_ = std::move(result->changes);
      affectedModelPaths_ = std::move(result->affectedModels);
      statusMessage_ = scanSummary(database_, changes_, affectedModelPaths_.size());

      if (result->eventRevision == eventRevision_) {
        pendingFileEvents_ = 0;
        autoScanPending_ = false;
      } else {
        autoScanPending_ = true;
        lastFilesystemEvent_ = std::chrono::steady_clock::now();
      }
    } else {
      statusMessage_ = "Asset index update failed: " + result->error;
      if (result->eventRevision == eventRevision_) {
        pendingFileEvents_ = 0;
        autoScanPending_ = false;
      } else {
        autoScanPending_ = true;
        lastFilesystemEvent_ = std::chrono::steady_clock::now();
      }
    }

    if (scanAgain_) {
      scanAgain_ = false;
      autoScanPending_ = true;
      lastFilesystemEvent_ = std::chrono::steady_clock::now();
    }
  }

  if (autoScanPending_ && !scanInProgress_ &&
      std::chrono::steady_clock::now() - lastFilesystemEvent_ >= kFilesystemDebounce) {
    autoScanPending_ = false;
    queueScan();
  }
}

void AssetProjectManager::workerLoop() {
  for (;;) {
    std::optional<ScanTask> task;
    {
      std::unique_lock lock(workerMutex_);
      workerCondition_.wait(lock, [this] {
        return workerStopping_ || pendingTask_.has_value();
      });
      if (workerStopping_ && !pendingTask_) return;
      task = std::move(pendingTask_);
      pendingTask_.reset();
    }

    if (!task) continue;

    ScanResult result;
    result.database = std::move(task->database);
    result.projectGeneration = task->projectGeneration;
    result.eventRevision = task->eventRevision;

    if (result.database.refresh(task->assetRoot, result.changes, &result.error)) {
      result.affectedModels = collectAffectedModels(
        task->database, result.database, result.changes);
      result.success = result.database.save(task->databaseFile, &result.error);
    }

    {
      std::lock_guard lock(workerMutex_);
      completedResult_ = std::move(result);
    }
  }
}

std::vector<std::filesystem::path> AssetProjectManager::collectAffectedModels(
    const AssetDatabase& previousDatabase,
    const AssetDatabase& currentDatabase,
    const std::vector<AssetDatabaseChange>& changes) {
  std::set<std::string> invalidatedIds;

  for (const auto& change : changes) {
    const auto oldPath = change.kind == AssetDatabaseChangeKind::Moved
      ? change.previousPath : change.relativePath;
    if (const auto* previous = findEntry(previousDatabase, oldPath)) {
      invalidatedIds.insert(previous->id);
      for (const auto& dependent : previousDatabase.dependentsOf(previous->id)) {
        invalidatedIds.insert(dependent);
      }
    }

    if (change.kind != AssetDatabaseChangeKind::Removed) {
      if (const auto* current = findEntry(currentDatabase, change.relativePath)) {
        invalidatedIds.insert(current->id);
        for (const auto& dependent : currentDatabase.dependentsOf(current->id)) {
          invalidatedIds.insert(dependent);
        }
      }
    }
  }

  std::vector<std::filesystem::path> affected;
  for (const auto& entry : currentDatabase.entries()) {
    if (invalidatedIds.contains(entry.id) && isModelPath(entry.relativePath)) {
      affected.push_back(entry.relativePath);
    }
  }
  std::sort(affected.begin(), affected.end(), [](const auto& left, const auto& right) {
    return pathKey(left) < pathKey(right);
  });
  affected.erase(std::unique(affected.begin(), affected.end(),
    [](const auto& left, const auto& right) {
      return pathKey(left) == pathKey(right);
    }), affected.end());
  return affected;
}

} // namespace rage
