#include "assets/AssetFileWatcher.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <array>
#include <cstddef>
#include <optional>
#include <utility>

namespace rage {
namespace {

std::string win32Error(DWORD code) {
  return "Win32 error " + std::to_string(static_cast<unsigned long>(code));
}

constexpr std::size_t kMaximumQueuedChanges = 8192U;

} // namespace

AssetFileWatcher::~AssetFileWatcher() {
  stop();
}

bool AssetFileWatcher::start(const std::filesystem::path& directory,
                             std::string* error) {
  stop();

  std::error_code filesystemError;
  const auto status = std::filesystem::symlink_status(directory, filesystemError);
  if (filesystemError || std::filesystem::is_symlink(status) ||
      !std::filesystem::is_directory(status)) {
    if (error) {
      *error = "Asset watcher root must be an existing directory without a symlink.";
    }
    return false;
  }

  const auto canonicalRoot = std::filesystem::canonical(directory, filesystemError);
  if (filesystemError) {
    if (error) *error = "Could not resolve asset watcher root: " + filesystemError.message();
    return false;
  }

  HANDLE directoryHandle = CreateFileW(
    canonicalRoot.c_str(), FILE_LIST_DIRECTORY,
    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
    nullptr, OPEN_EXISTING,
    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
  if (directoryHandle == INVALID_HANDLE_VALUE) {
    if (error) *error = "Could not watch project Assets directory: " +
                        win32Error(GetLastError());
    return false;
  }

  HANDLE stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!stopEvent) {
    const DWORD failure = GetLastError();
    CloseHandle(directoryHandle);
    if (error) *error = "Could not create asset watcher stop event: " +
                        win32Error(failure);
    return false;
  }

  root_ = canonicalRoot;
  directoryHandle_ = directoryHandle;
  stopEvent_ = stopEvent;
  {
    std::lock_guard lock(queueMutex_);
    queue_.clear();
  }
  running_.store(true);

  try {
    worker_ = std::thread(&AssetFileWatcher::run, this);
  } catch (const std::exception& exception) {
    running_.store(false);
    CloseHandle(stopEvent);
    CloseHandle(directoryHandle);
    stopEvent_ = nullptr;
    directoryHandle_ = nullptr;
    if (error) *error = "Could not start asset watcher thread: " +
                        std::string(exception.what());
    return false;
  }

  if (error) error->clear();
  return true;
}

void AssetFileWatcher::stop() noexcept {
  running_.store(false);

  const auto directoryHandle = static_cast<HANDLE>(directoryHandle_);
  const auto stopEvent = static_cast<HANDLE>(stopEvent_);
  if (stopEvent) SetEvent(stopEvent);
  if (directoryHandle && directoryHandle != INVALID_HANDLE_VALUE) {
    CancelIoEx(directoryHandle, nullptr);
  }

  if (worker_.joinable()) worker_.join();

  if (directoryHandle && directoryHandle != INVALID_HANDLE_VALUE) {
    CloseHandle(directoryHandle);
  }
  if (stopEvent) CloseHandle(stopEvent);
  directoryHandle_ = nullptr;
  stopEvent_ = nullptr;
  root_.clear();

  std::lock_guard lock(queueMutex_);
  queue_.clear();
}

std::vector<AssetFileChange> AssetFileWatcher::poll() {
  std::vector<AssetFileChange> result;
  std::lock_guard lock(queueMutex_);
  result.swap(queue_);
  return result;
}

void AssetFileWatcher::enqueue(AssetFileChange change) {
  std::lock_guard lock(queueMutex_);
  if (queue_.size() >= kMaximumQueuedChanges) {
    queue_.clear();
    queue_.push_back({AssetFileChangeKind::RescanRequired, {}, {}});
    return;
  }
  queue_.push_back(std::move(change));
}

void AssetFileWatcher::run() noexcept {
  const auto directoryHandle = static_cast<HANDLE>(directoryHandle_);
  const auto stopEvent = static_cast<HANDLE>(stopEvent_);
  HANDLE completionEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!completionEvent) {
    running_.store(false);
    return;
  }

  alignas(DWORD) std::array<std::byte, 64U * 1024U> buffer{};
  std::optional<std::filesystem::path> pendingRenameFrom;

  while (running_.load()) {
    OVERLAPPED overlapped{};
    overlapped.hEvent = completionEvent;
    ResetEvent(completionEvent);

    DWORD bytesTransferred = 0;
    const BOOL requested = ReadDirectoryChangesW(
      directoryHandle, buffer.data(), static_cast<DWORD>(buffer.size()), TRUE,
      FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
      FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE |
      FILE_NOTIFY_CHANGE_CREATION,
      nullptr, &overlapped, nullptr);

    if (!requested && GetLastError() != ERROR_IO_PENDING) break;

    HANDLE waitHandles[]{stopEvent, completionEvent};
    const DWORD waitResult = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);
    if (waitResult == WAIT_OBJECT_0) {
      CancelIoEx(directoryHandle, &overlapped);
      DWORD ignored = 0;
      GetOverlappedResult(directoryHandle, &overlapped, &ignored, TRUE);
      break;
    }
    if (waitResult != WAIT_OBJECT_0 + 1U) break;

    if (!GetOverlappedResult(directoryHandle, &overlapped,
                             &bytesTransferred, FALSE)) {
      const DWORD failure = GetLastError();
      if (failure == ERROR_NOTIFY_ENUM_DIR) {
        enqueue({AssetFileChangeKind::RescanRequired, {}, {}});
        continue;
      }
      if (failure == ERROR_OPERATION_ABORTED) break;
      break;
    }

    if (bytesTransferred == 0U) {
      enqueue({AssetFileChangeKind::RescanRequired, {}, {}});
      continue;
    }

    auto* notification =
      reinterpret_cast<FILE_NOTIFY_INFORMATION*>(buffer.data());
    for (;;) {
      const std::wstring name(
        notification->FileName,
        notification->FileNameLength / sizeof(wchar_t));
      const std::filesystem::path relativePath(name);

      switch (notification->Action) {
        case FILE_ACTION_ADDED:
          if (pendingRenameFrom) {
            enqueue({AssetFileChangeKind::Removed, *pendingRenameFrom, {}});
            pendingRenameFrom.reset();
          }
          enqueue({AssetFileChangeKind::Added, relativePath, {}});
          break;
        case FILE_ACTION_REMOVED:
          if (pendingRenameFrom) {
            enqueue({AssetFileChangeKind::Removed, *pendingRenameFrom, {}});
            pendingRenameFrom.reset();
          }
          enqueue({AssetFileChangeKind::Removed, relativePath, {}});
          break;
        case FILE_ACTION_MODIFIED:
          if (pendingRenameFrom) {
            enqueue({AssetFileChangeKind::Removed, *pendingRenameFrom, {}});
            pendingRenameFrom.reset();
          }
          enqueue({AssetFileChangeKind::Modified, relativePath, {}});
          break;
        case FILE_ACTION_RENAMED_OLD_NAME:
          if (pendingRenameFrom) {
            enqueue({AssetFileChangeKind::Removed, *pendingRenameFrom, {}});
          }
          pendingRenameFrom = relativePath;
          break;
        case FILE_ACTION_RENAMED_NEW_NAME:
          if (pendingRenameFrom) {
            enqueue({AssetFileChangeKind::Renamed, relativePath, *pendingRenameFrom});
            pendingRenameFrom.reset();
          } else {
            enqueue({AssetFileChangeKind::Added, relativePath, {}});
          }
          break;
        default:
          enqueue({AssetFileChangeKind::RescanRequired, {}, {}});
          break;
      }

      if (notification->NextEntryOffset == 0U) break;
      notification = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(
        reinterpret_cast<std::byte*>(notification) + notification->NextEntryOffset);
    }
  }

  if (pendingRenameFrom) {
    enqueue({AssetFileChangeKind::Removed, *pendingRenameFrom, {}});
  }
  CloseHandle(completionEvent);
  running_.store(false);
}

} // namespace rage
