#pragma once

#include <filesystem>
#include <string>

namespace rage {

// Windows Media Control Interface preview backend for WAV project assets.
// The desktop editor currently exposes one preview channel; this is deliberately
// separate from a future multi-voice/spatial runtime mixer.
class AudioSystem final {
public:
  bool playWave(const std::filesystem::path& path, bool loop = false,
                float volume = 1.0F, std::string* error = nullptr);
  bool pause(std::string* error = nullptr);
  bool resume(std::string* error = nullptr);
  void stop();

  bool setVolume(float volume, std::string* error = nullptr);
  [[nodiscard]] float volume() const noexcept { return volume_; }
  [[nodiscard]] bool isPlaying() const noexcept { return playing_ && !paused_; }
  [[nodiscard]] bool isPaused() const noexcept { return paused_; }
  [[nodiscard]] const std::filesystem::path& currentPath() const noexcept { return currentPath_; }

private:
  bool send(const std::wstring& command, std::string* error = nullptr) const;
  std::filesystem::path currentPath_;
  float volume_{0.8F};
  bool opened_{false};
  bool playing_{false};
  bool paused_{false};
};

} // namespace rage
