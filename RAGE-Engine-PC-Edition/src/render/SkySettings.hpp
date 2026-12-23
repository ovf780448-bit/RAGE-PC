#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <string_view>

namespace rage::render {

struct LocalClockReading {
  int year{0};
  int dayOfYear{0};
  int hour{0};
  int minute{0};
  int second{0};
  int dateKey{0};
  int minuteOfDay{0};
  float hourOfDay{12.0F};
};

[[nodiscard]] inline LocalClockReading readLocalClock() noexcept {
  const auto now = std::chrono::system_clock::now();
  const std::time_t timestamp = std::chrono::system_clock::to_time_t(now);
  std::tm local{};
#if defined(_WIN32)
  if (localtime_s(&local, &timestamp) != 0) return {};
#else
  if (localtime_r(&timestamp, &local) == nullptr) return {};
#endif
  LocalClockReading result;
  result.year = local.tm_year + 1900;
  result.dayOfYear = local.tm_yday;
  result.hour = local.tm_hour;
  result.minute = local.tm_min;
  result.second = local.tm_sec;
  result.dateKey = result.year * 400 + result.dayOfYear;
  result.minuteOfDay = result.hour * 60 + result.minute;
  result.hourOfDay = static_cast<float>(result.hour) +
    static_cast<float>(result.minute) / 60.0F +
    static_cast<float>(result.second) / 3600.0F;
  return result;
}

[[nodiscard]] inline bool parseLocalTimeOfDay(std::string_view value,
                                               int& minuteOfDay) noexcept {
  if (value.size() != 5U || value[2] != ':') return false;
  const auto digit = [](char character) {
    return character >= '0' && character <= '9';
  };
  if (!digit(value[0]) || !digit(value[1]) || !digit(value[3]) || !digit(value[4])) {
    return false;
  }
  const int hour = (value[0] - '0') * 10 + (value[1] - '0');
  const int minute = (value[3] - '0') * 10 + (value[4] - '0');
  if (hour > 23 || minute > 59) return false;
  minuteOfDay = hour * 60 + minute;
  return true;
}

[[nodiscard]] inline bool localTimeCrossed(int previousDateKey, int previousMinute,
                                            int currentDateKey, int currentMinute,
                                            int targetMinute) noexcept {
  if (targetMinute < 0 || targetMinute >= 1440 ||
      currentMinute < 0 || currentMinute >= 1440) return false;
  if (currentDateKey == previousDateKey) {
    return currentMinute > previousMinute &&
      targetMinute > previousMinute && targetMinute <= currentMinute;
  }
  return currentDateKey > previousDateKey && targetMinute <= currentMinute;
}

[[nodiscard]] inline glm::vec3 srgbHexColor(unsigned int value) noexcept {
  return {
    static_cast<float>((value >> 16U) & 0xFFU) / 255.0F,
    static_cast<float>((value >> 8U) & 0xFFU) / 255.0F,
    static_cast<float>(value & 0xFFU) / 255.0F
  };
}

[[nodiscard]] inline float srgbToLinearChannel(float value) noexcept {
  return value <= 0.04045F ? value / 12.92F
    : std::pow((value + 0.055F) / 1.055F, 2.4F);
}

[[nodiscard]] inline float linearToSrgbChannel(float value) noexcept {
  value = std::max(value, 0.0F);
  return value <= 0.0031308F ? value * 12.92F
    : 1.055F * std::pow(value, 1.0F / 2.4F) - 0.055F;
}

[[nodiscard]] inline glm::vec3 srgbToLinearColor(glm::vec3 value) noexcept {
  return {srgbToLinearChannel(value.r), srgbToLinearChannel(value.g),
          srgbToLinearChannel(value.b)};
}

[[nodiscard]] inline glm::vec3 linearToSrgbColor(glm::vec3 value) noexcept {
  return {linearToSrgbChannel(value.r), linearToSrgbChannel(value.g),
          linearToSrgbChannel(value.b)};
}

[[nodiscard]] inline glm::vec3 mixSrgbLinear(glm::vec3 a, glm::vec3 b,
                                              float amount) noexcept {
  return linearToSrgbColor(glm::mix(srgbToLinearColor(a),
                                    srgbToLinearColor(b),
                                    std::clamp(amount, 0.0F, 1.0F)));
}

[[nodiscard]] inline bool parseSrgbHexColor(std::string_view value,
                                            glm::vec3& color) noexcept {
  if (value.size() != 7U || value[0] != '#') return false;
  unsigned int parsed = 0U;
  for (std::size_t index = 1; index < value.size(); ++index) {
    const char character = value[index];
    unsigned int nibble = 0U;
    if (character >= '0' && character <= '9') nibble = static_cast<unsigned int>(character - '0');
    else if (character >= 'a' && character <= 'f') nibble = static_cast<unsigned int>(character - 'a' + 10);
    else if (character >= 'A' && character <= 'F') nibble = static_cast<unsigned int>(character - 'A' + 10);
    else return false;
    parsed = (parsed << 4U) | nibble;
  }
  color = srgbHexColor(parsed);
  return true;
}

inline const std::array<float, 6> kSkyPaletteHours{{
  5.5F, 7.5F, 9.5F, 12.0F, 15.0F, 18.5F
}};

inline const std::array<glm::vec3, 6> kSkyZenithPaletteSrgb{{
  srgbHexColor(0x4179AFU), // early blue
  srgbHexColor(0x93B4D7U), // soft morning blue
  srgbHexColor(0x89CFF0U), // clear cyan-blue
  srgbHexColor(0x87CEEBU), // Sky Blue at solar noon
  srgbHexColor(0xAEC6D2U), // pale afternoon blue
  srgbHexColor(0x8DA4BCU)  // cool late-day blue-gray
}};

[[nodiscard]] inline glm::vec3 skyPaletteColorAt(float hour) noexcept {
  const float wrappedHour = std::isfinite(hour)
    ? std::fmod(std::fmod(hour, 24.0F) + 24.0F, 24.0F) : 12.0F;
  if (wrappedHour <= kSkyPaletteHours.front()) return kSkyZenithPaletteSrgb.front();
  if (wrappedHour >= kSkyPaletteHours.back()) return kSkyZenithPaletteSrgb.back();
  for (std::size_t index = 0; index + 1U < kSkyPaletteHours.size(); ++index) {
    if (wrappedHour <= kSkyPaletteHours[index + 1U]) {
      const float raw = (wrappedHour - kSkyPaletteHours[index]) /
        (kSkyPaletteHours[index + 1U] - kSkyPaletteHours[index]);
      const float blend = raw * raw * (3.0F - 2.0F * raw);
      return mixSrgbLinear(kSkyZenithPaletteSrgb[index],
                           kSkyZenithPaletteSrgb[index + 1U], blend);
    }
  }
  return kSkyZenithPaletteSrgb.back();
}

struct SkySettings {
  bool useTimePalette{true};
  bool useLocalTime{true};
  glm::vec3 zenithColorSrgb{srgbHexColor(0x8DA4BCU)};
  glm::vec3 horizonColorSrgb{srgbHexColor(0xDFECF7U)};
  float timeOfDayHours{12.0F};
  float altitudeMeters{2.0F};
  float relativeHumidity{0.45F};
  float aerosolPollution{0.08F};
  glm::vec3 transitionStartSrgb{srgbHexColor(0x8DA4BCU)};
  glm::vec3 transitionTargetSrgb{srgbHexColor(0x8DA4BCU)};
  float transitionDurationSeconds{0.0F};
  float transitionElapsedSeconds{0.0F};

  [[nodiscard]] glm::vec3 currentZenithColorSrgb() const noexcept {
    if (transitionDurationSeconds <= 0.0F) {
      return useTimePalette ? skyPaletteColorAt(timeOfDayHours) : zenithColorSrgb;
    }
    const float t = std::clamp(transitionElapsedSeconds /
      std::max(transitionDurationSeconds, 1.0e-4F), 0.0F, 1.0F);
    return mixSrgbLinear(transitionStartSrgb, transitionTargetSrgb, t * t * (3.0F - 2.0F * t));
  }

  void setZenithColor(glm::vec3 target, float durationSeconds = 0.0F) noexcept {
    const glm::vec3 start = currentZenithColorSrgb();
    target = glm::clamp(target, glm::vec3(0.0F), glm::vec3(1.0F));
    useTimePalette = false;
    transitionStartSrgb = start;
    transitionTargetSrgb = target;
    transitionDurationSeconds = std::isfinite(durationSeconds)
      ? std::clamp(durationSeconds, 0.0F, 86400.0F) : 0.0F;
    transitionElapsedSeconds = 0.0F;
    if (transitionDurationSeconds <= 0.0F) {
      zenithColorSrgb = target;
      transitionStartSrgb = target;
      transitionTargetSrgb = target;
    }
  }

  void setHorizonColor(glm::vec3 target) noexcept {
    horizonColorSrgb = glm::clamp(target, glm::vec3(0.0F), glm::vec3(1.0F));
  }

  void advanceTransition(float deltaSeconds) noexcept {
    if (transitionDurationSeconds <= 0.0F) return;
    const float safeDelta = std::isfinite(deltaSeconds)
      ? std::clamp(deltaSeconds, 0.0F, 0.25F) : 0.0F;
    transitionElapsedSeconds = std::min(
      transitionElapsedSeconds + safeDelta, transitionDurationSeconds);
    if (transitionElapsedSeconds >= transitionDurationSeconds) {
      zenithColorSrgb = transitionTargetSrgb;
      transitionStartSrgb = transitionTargetSrgb;
      transitionDurationSeconds = 0.0F;
      transitionElapsedSeconds = 0.0F;
    } else {
      zenithColorSrgb = currentZenithColorSrgb();
    }
  }
};

[[nodiscard]] inline SkySettings sanitizeSkySettings(SkySettings value) noexcept {
  const auto finiteOr = [](float number, float fallback) {
    return std::isfinite(number) ? number : fallback;
  };
  const auto sanitizeColor = [](glm::vec3 color, glm::vec3 fallback) {
    if (!std::isfinite(color.r) || !std::isfinite(color.g) || !std::isfinite(color.b)) return fallback;
    return glm::clamp(color, glm::vec3(0.0F), glm::vec3(1.0F));
  };
  value.zenithColorSrgb = sanitizeColor(value.zenithColorSrgb, srgbHexColor(0x8DA4BCU));
  value.horizonColorSrgb = sanitizeColor(value.horizonColorSrgb, srgbHexColor(0xDFECF7U));
  value.transitionStartSrgb = sanitizeColor(value.transitionStartSrgb, value.zenithColorSrgb);
  value.transitionTargetSrgb = sanitizeColor(value.transitionTargetSrgb, value.zenithColorSrgb);
  value.timeOfDayHours = std::fmod(std::fmod(finiteOr(value.timeOfDayHours, 12.0F), 24.0F) + 24.0F, 24.0F);
  value.altitudeMeters = std::clamp(finiteOr(value.altitudeMeters, 2.0F), 0.0F, 100000.0F);
  value.relativeHumidity = std::clamp(finiteOr(value.relativeHumidity, 0.45F), 0.0F, 1.0F);
  value.aerosolPollution = std::clamp(finiteOr(value.aerosolPollution, 0.08F), 0.0F, 1.0F);
  value.transitionDurationSeconds = std::clamp(finiteOr(value.transitionDurationSeconds, 0.0F), 0.0F, 86400.0F);
  value.transitionElapsedSeconds = std::clamp(
    finiteOr(value.transitionElapsedSeconds, 0.0F), 0.0F, value.transitionDurationSeconds);
  return value;
}

} // namespace rage::render
