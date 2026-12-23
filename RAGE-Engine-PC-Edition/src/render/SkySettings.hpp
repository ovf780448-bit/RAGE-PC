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
  float utcOffsetHours{0.0F};
};

// Gregorian civil date to seconds since the Unix epoch. Keeping this local
// avoids platform-specific tm_gmtoff and DST APIs on Windows and POSIX.
[[nodiscard]] inline std::int64_t civilSeconds(const std::tm& value) noexcept {
  int year = value.tm_year + 1900;
  const unsigned month = static_cast<unsigned>(value.tm_mon + 1);
  const unsigned day = static_cast<unsigned>(value.tm_mday);
  year -= month <= 2U ? 1 : 0;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
  const unsigned adjustedMonth = month > 2U ? month - 3U : month + 9U;
  const unsigned dayOfYear =
    (153U * adjustedMonth + 2U) / 5U + day - 1U;
  const unsigned dayOfEra = yearOfEra * 365U + yearOfEra / 4U -
    yearOfEra / 100U + dayOfYear;
  const std::int64_t days = static_cast<std::int64_t>(era) * 146097LL +
    static_cast<std::int64_t>(dayOfEra) - 719468LL;
  return days * 86400LL + static_cast<std::int64_t>(value.tm_hour) * 3600LL +
    static_cast<std::int64_t>(value.tm_min) * 60LL + value.tm_sec;
}

[[nodiscard]] inline bool isLeapYear(int year) noexcept {
  return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

[[nodiscard]] inline LocalClockReading readLocalClock() noexcept {
  const auto now = std::chrono::system_clock::now();
  const std::time_t timestamp = std::chrono::system_clock::to_time_t(now);
  std::tm local{};
  std::tm utc{};
#if defined(_WIN32)
  if (localtime_s(&local, &timestamp) != 0 ||
      gmtime_s(&utc, &timestamp) != 0) return {};
#else
  if (localtime_r(&timestamp, &local) == nullptr ||
      gmtime_r(&timestamp, &utc) == nullptr) return {};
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
  result.utcOffsetHours = static_cast<float>(
    civilSeconds(local) - civilSeconds(utc)) / 3600.0F;
  return result;
}

struct SolarPosition {
  float solarTimeHours{12.0F};
  float solarElevationRadians{1.57079632679F};
  float solarDeclinationRadians{0.0F};
  float solarAzimuthRadians{0.0F};
  float equationOfTimeMinutes{0.0F};
};

[[nodiscard]] inline SolarPosition calculateSolarPosition(
    const LocalClockReading& clock, float latitudeDegrees,
    float longitudeDegrees) noexcept {
  constexpr float pi = 3.14159265358979323846F;
  constexpr float degreesToRadians = pi / 180.0F;
  const float latitude = std::clamp(
    std::isfinite(latitudeDegrees) ? latitudeDegrees : 0.0F, -90.0F, 90.0F);
  const float longitude = std::clamp(
    std::isfinite(longitudeDegrees) ? longitudeDegrees : 0.0F, -180.0F, 180.0F);
  const int yearDays = isLeapYear(clock.year) ? 366 : 365;
  const float day = static_cast<float>(std::clamp(clock.dayOfYear, 0, yearDays - 1));
  const float hour = std::isfinite(clock.hourOfDay)
    ? std::clamp(clock.hourOfDay, 0.0F, 24.0F) : 12.0F;
  const float gamma = (2.0F * pi / static_cast<float>(yearDays)) *
    (day + (hour - 12.0F) / 24.0F);

  const float equationOfTime = 229.18F * (
    0.000075F + 0.001868F * std::cos(gamma) -
    0.032077F * std::sin(gamma) -
    0.014615F * std::cos(2.0F * gamma) -
    0.040849F * std::sin(2.0F * gamma));
  const float declination =
    0.006918F - 0.399912F * std::cos(gamma) +
    0.070257F * std::sin(gamma) - 0.006758F * std::cos(2.0F * gamma) +
    0.000907F * std::sin(2.0F * gamma) - 0.002697F * std::cos(3.0F * gamma) +
    0.001480F * std::sin(3.0F * gamma);

  // NOAA true-solar-time correction: equation of time, east-positive longitude,
  // and the operating system's current UTC offset (including daylight saving).
  float trueSolarMinutes = hour * 60.0F + equationOfTime +
    4.0F * longitude - 60.0F * clock.utcOffsetHours;
  trueSolarMinutes = std::fmod(std::fmod(trueSolarMinutes, 1440.0F) + 1440.0F, 1440.0F);
  const float hourAngle = (trueSolarMinutes / 4.0F - 180.0F) * degreesToRadians;
  const float latitudeRadians = latitude * degreesToRadians;
  const float cosZenith = std::clamp(
    std::sin(latitudeRadians) * std::sin(declination) +
    std::cos(latitudeRadians) * std::cos(declination) * std::cos(hourAngle),
    -1.0F, 1.0F);

  const float east = -std::cos(declination) * std::sin(hourAngle);
  const float north = std::cos(latitudeRadians) * std::sin(declination) -
    std::sin(latitudeRadians) * std::cos(declination) * std::cos(hourAngle);
  float azimuth = std::atan2(east, north);
  if (azimuth < 0.0F) azimuth += 2.0F * pi;

  return {
    trueSolarMinutes / 60.0F,
    std::asin(cosZenith),
    declination,
    azimuth,
    equationOfTime
  };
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
  float latitudeDegrees{0.0F};
  float longitudeDegrees{0.0F};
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

  void setZenithColorAtPaletteHour(glm::vec3 target, float durationSeconds,
                                    float currentSolarHour) noexcept {
    const glm::vec3 start = transitionDurationSeconds > 0.0F
      ? currentZenithColorSrgb()
      : (useTimePalette ? skyPaletteColorAt(currentSolarHour) : zenithColorSrgb);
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

  // Convenience overload for callers that intentionally use the stored
  // civil/manual time as their palette time.
  void setZenithColor(glm::vec3 target, float durationSeconds = 0.0F) noexcept {
    setZenithColorAtPaletteHour(target, durationSeconds, timeOfDayHours);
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

[[nodiscard]] inline LocalClockReading clockForSkySettings(
    const SkySettings& settings, LocalClockReading clock) noexcept {
  if (!settings.useLocalTime) {
    const float civilHours = std::clamp(settings.timeOfDayHours, 0.0F, 23.999F);
    clock.hour = static_cast<int>(civilHours);
    const float minuteRemainder =
      (civilHours - static_cast<float>(clock.hour)) * 60.0F;
    clock.minute = static_cast<int>(minuteRemainder);
    clock.second = static_cast<int>(
      (minuteRemainder - static_cast<float>(clock.minute)) * 60.0F);
    clock.minuteOfDay = clock.hour * 60 + clock.minute;
    clock.hourOfDay = civilHours;
  }
  return clock;
}

[[nodiscard]] inline SolarPosition solarPositionForSky(
    const SkySettings& settings, LocalClockReading localClock) noexcept {
  const auto clock = clockForSkySettings(settings, localClock);
  return calculateSolarPosition(clock, settings.latitudeDegrees,
                                settings.longitudeDegrees);
}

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
  value.latitudeDegrees = std::clamp(finiteOr(value.latitudeDegrees, 0.0F), -90.0F, 90.0F);
  value.longitudeDegrees = std::clamp(finiteOr(value.longitudeDegrees, 0.0F), -180.0F, 180.0F);
  value.relativeHumidity = std::clamp(finiteOr(value.relativeHumidity, 0.45F), 0.0F, 1.0F);
  value.aerosolPollution = std::clamp(finiteOr(value.aerosolPollution, 0.08F), 0.0F, 1.0F);
  value.transitionDurationSeconds = std::clamp(finiteOr(value.transitionDurationSeconds, 0.0F), 0.0F, 86400.0F);
  value.transitionElapsedSeconds = std::clamp(
    finiteOr(value.transitionElapsedSeconds, 0.0F), 0.0F, value.transitionDurationSeconds);
  return value;
}

} // namespace rage::render
