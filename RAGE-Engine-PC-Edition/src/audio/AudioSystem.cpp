#include "audio/AudioSystem.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace rage {
namespace {
constexpr wchar_t kAudioAlias[] = L"RAGEAudioPreview";

std::wstring quotePath(const std::filesystem::path& path) {
  std::wstring value = path.wstring();
  if (value.find(L'"') != std::wstring::npos) return {};
  return L"\"" + value + L"\"";
}
}

bool AudioSystem::send(const std::wstring& command, std::string* error) const {
  const MCIERROR result = mciSendStringW(command.c_str(), nullptr, 0, nullptr);
  if (result == 0) {
    if (error) error->clear();
    return true;
  }
  if (error) {
    wchar_t message[256]{};
    if (mciGetErrorStringW(result, message, static_cast<UINT>(std::size(message)))) {
      *error = std::filesystem::path(message).string();
    } else {
      *error = "Windows MCI audio command failed (code " + std::to_string(result) + ").";
    }
  }
  return false;
}

bool AudioSystem::playWave(const std::filesystem::path& path, bool loop,
                           float volume, std::string* error) {
  if (!std::filesystem::exists(path) || !std::filesystem::is_regular_file(path)) {
    if (error) *error = "The selected WAV file does not exist.";
    return false;
  }
  if (path.extension() != L".wav" && path.extension() != L".WAV") {
    if (error) *error = "The desktop audio preview currently accepts WAV files.";
    return false;
  }
  const std::wstring quoted = quotePath(std::filesystem::absolute(path));
  if (quoted.empty()) {
    if (error) *error = "The WAV file path contains an unsupported quotation mark.";
    return false;
  }

  stop();
  if (!send(L"open " + quoted + L" type waveaudio alias " + kAudioAlias, error)) return false;
  currentPath_ = std::filesystem::absolute(path);
  opened_ = true;
  if (!setVolume(volume, error)) {
    stop();
    return false;
  }
  if (!send(std::wstring(L"play ") + kAudioAlias + (loop ? L" repeat" : L""), error)) {
    stop();
    return false;
  }
  playing_ = true;
  paused_ = false;
  return true;
}

bool AudioSystem::pause(std::string* error) {
  if (!playing_ || paused_) {
    if (error) *error = "No playing audio preview is available to pause.";
    return false;
  }
  if (!send(std::wstring(L"pause ") + kAudioAlias, error)) return false;
  paused_ = true;
  return true;
}

bool AudioSystem::resume(std::string* error) {
  if (!playing_ || !paused_) {
    if (error) *error = "No paused audio preview is available to resume.";
    return false;
  }
  if (!send(std::wstring(L"resume ") + kAudioAlias, error)) return false;
  paused_ = false;
  return true;
}

void AudioSystem::stop() {
  if (opened_) {
    send(std::wstring(L"stop ") + kAudioAlias, nullptr);
    send(std::wstring(L"close ") + kAudioAlias, nullptr);
  }
  opened_ = false;
  playing_ = false;
  paused_ = false;
  currentPath_.clear();
}

bool AudioSystem::setVolume(float volume, std::string* error) {
  if (!std::isfinite(volume)) volume = 0.8F;
  volume_ = std::clamp(volume, 0.0F, 1.0F);
  if (!opened_) {
    if (error) error->clear();
    return true;
  }
  const int mciVolume = static_cast<int>(std::lround(volume_ * 1000.0F));
  return send(std::wstring(L"setaudio ") + kAudioAlias +
              L" volume to " + std::to_wstring(mciVolume), error);
}

} // namespace rage
