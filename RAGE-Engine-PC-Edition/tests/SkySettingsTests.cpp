#include "render/SkySettings.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}
}

int main() {
  try {
    using namespace rage::render;
    glm::vec3 parsed{0.0F};
    require(parseSrgbHexColor("#87CEEB", parsed), "Valid Sky Blue hex was rejected.");
    require(glm::length(parsed - srgbHexColor(0x87CEEBU)) < 1.0e-6F,
            "Hex parser changed the sRGB swatch.");
    require(!parseSrgbHexColor("#87CEEG", parsed), "Invalid hex digit was accepted.");
    require(!parseSrgbHexColor("87CEEB", parsed), "Missing # prefix was accepted.");
    require(glm::length(skyPaletteColorAt(12.0F) - srgbHexColor(0x87CEEBU)) < 1.0e-6F,
            "The noon palette stop must be #87CEEB.");

    int minute = -1;
    require(parseLocalTimeOfDay("18:45", minute) && minute == 1125,
            "Local HH:MM conversion failed.");
    require(!parseLocalTimeOfDay("24:00", minute), "Hour 24 was accepted.");
    require(localTimeCrossed(100, 1078, 100, 1080, 1080),
            "Same-day schedule crossing was missed.");
    require(localTimeCrossed(100, 1438, 101, 0, 0),
            "Schedule crossing midnight was missed.");
    require(!localTimeCrossed(100, 1080, 100, 1140, 1020),
            "A schedule already passed earlier today fired late.");

    SkySettings sky;
    sky.useTimePalette = true;
    sky.timeOfDayHours = 12.0F;
    sky.setZenithColor(srgbHexColor(0x00BFFFU), 2.0F);
    require(!sky.useTimePalette, "Manual color did not disable the daily palette.");
    require(glm::length(sky.currentZenithColorSrgb() - srgbHexColor(0x87CEEBU)) < 1.0e-5F,
            "Color transition did not start from the active noon palette color.");
    for (int frame = 0; frame < 4; ++frame) sky.advanceTransition(0.25F);
    require(glm::length(sky.currentZenithColorSrgb() -
              mixSrgbLinear(srgbHexColor(0x87CEEBU), srgbHexColor(0x00BFFFU), 0.5F)) < 1.0e-4F,
            "Color transition midpoint was incorrect.");
    for (int frame = 0; frame < 4; ++frame) sky.advanceTransition(0.25F);
    require(glm::length(sky.currentZenithColorSrgb() - srgbHexColor(0x00BFFFU)) < 1.0e-5F,
            "Color transition did not reach its target.");

    LocalClockReading equinoxClock;
    equinoxClock.year = 2024;
    equinoxClock.dayOfYear = 79; // 20 March in leap year 2024.
    equinoxClock.hour = 12;
    equinoxClock.minute = 8;
    equinoxClock.hourOfDay = 12.0F + 8.0F / 60.0F;
    equinoxClock.utcOffsetHours = 0.0F;
    const SolarPosition equinoxSun = calculateSolarPosition(equinoxClock, 0.0F, 0.0F);
    require(equinoxSun.solarElevationRadians > 88.0F * 0.01745329252F,
            "Equatorial equinox sun should be near zenith at apparent solar noon.");

    equinoxClock.dayOfYear = 171; // June solstice season.
    equinoxClock.hourOfDay = 12.0F;
    const SolarPosition northernSummer = calculateSolarPosition(equinoxClock, 60.0F, 0.0F);
    equinoxClock.dayOfYear = 354; // December solstice season.
    const SolarPosition northernWinter = calculateSolarPosition(equinoxClock, 60.0F, 0.0F);
    require(northernSummer.solarElevationRadians >
              northernWinter.solarElevationRadians + 0.70F,
            "Solar elevation must reflect latitude and seasonal declination.");

    const SolarPosition eastLongitude = calculateSolarPosition(equinoxClock, 0.0F, 15.0F);
    require(std::abs((eastLongitude.solarTimeHours -
              northernWinter.solarTimeHours) - 1.0F) < 1.0e-3F,
            "A 15-degree eastward longitude shift should advance true solar time by one hour.");

    LocalClockReading utcMinusThree = equinoxClock;
    utcMinusThree.hourOfDay = 12.0F;
    utcMinusThree.utcOffsetHours = -3.0F;
    const SolarPosition timezoneAligned = calculateSolarPosition(utcMinusThree, 0.0F, -45.0F);
    utcMinusThree.utcOffsetHours = 0.0F;
    const SolarPosition utcReference = calculateSolarPosition(utcMinusThree, 0.0F, 0.0F);
    require(std::abs(timezoneAligned.solarTimeHours - utcReference.solarTimeHours) < 1.0e-4F,
            "Timezone meridian and UTC offset should cancel at the matching longitude.");

    SkySettings localClockSky;
    localClockSky.useTimePalette = true;
    localClockSky.useLocalTime = true;
    localClockSky.timeOfDayHours = 18.0F; // Keep this civil clock value in the scene.
    LocalClockReading localEvening = equinoxClock;
    localEvening.hourOfDay = 18.0F;
    localEvening.utcOffsetHours = -3.0F;
    localClockSky.longitudeDegrees = -60.0F;
    const SolarPosition eveningSun = solarPositionForSky(localClockSky, localEvening);
    require(std::abs(localClockSky.timeOfDayHours - 18.0F) < 1.0e-6F,
            "Solar conversion must not overwrite the scene's civil local time.");
    const glm::vec3 expectedSolarPalette = skyPaletteColorAt(eveningSun.solarTimeHours);
    localClockSky.setZenithColorAtPaletteHour(
      srgbHexColor(0x00BFFFU), 2.0F, eveningSun.solarTimeHours);
    require(glm::length(localClockSky.transitionStartSrgb - expectedSolarPalette) < 1.0e-5F,
            "A manual transition must start at the currently visible true-solar palette color.");
    require(std::abs(localClockSky.timeOfDayHours - 18.0F) < 1.0e-6F,
            "A solar-time transition must preserve the saved civil local time.");

    SkySettings manualClockSky;
    manualClockSky.useLocalTime = false;
    manualClockSky.timeOfDayHours = 12.5F;
    manualClockSky.latitudeDegrees = -3.0F;
    manualClockSky.longitudeDegrees = -60.0F;
    const SolarPosition manualSolar = solarPositionForSky(manualClockSky, localEvening);
    LocalClockReading explicitManualClock = localEvening;
    explicitManualClock.hourOfDay = 12.5F;
    const SolarPosition directManualSolar = calculateSolarPosition(
      explicitManualClock, manualClockSky.latitudeDegrees, manualClockSky.longitudeDegrees);
    require(std::abs(manualSolar.solarTimeHours - directManualSolar.solarTimeHours) < 1.0e-5F &&
            std::abs(manualClockSky.timeOfDayHours - 12.5F) < 1.0e-6F,
            "Manual civil time must be converted to solar time exactly once.");

    sky.altitudeMeters = 1.0e9F;
    sky.latitudeDegrees = 120.0F;
    sky.longitudeDegrees = -999.0F;
    sky.relativeHumidity = -2.0F;
    sky.aerosolPollution = 4.0F;
    sky = sanitizeSkySettings(sky);
    require(sky.altitudeMeters == 100000.0F &&
            sky.latitudeDegrees == 90.0F &&
            sky.longitudeDegrees == -180.0F &&
            sky.relativeHumidity == 0.0F &&
            sky.aerosolPollution == 1.0F,
            "Atmosphere condition sanitization failed.");

    std::cout << "PASS: sky palette, local-time boundaries, transitions and atmospheric controls\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
}
