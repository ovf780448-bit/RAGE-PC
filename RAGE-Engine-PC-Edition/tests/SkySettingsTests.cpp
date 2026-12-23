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
    sky.advanceTransition(1.0F);
    require(glm::length(sky.currentZenithColorSrgb() -
              mixSrgbLinear(srgbHexColor(0x87CEEBU), srgbHexColor(0x00BFFFU), 0.5F)) < 1.0e-4F,
            "Color transition midpoint was incorrect.");
    sky.advanceTransition(1.0F);
    require(glm::length(sky.currentZenithColorSrgb() - srgbHexColor(0x00BFFFU)) < 1.0e-5F,
            "Color transition did not reach its target.");

    sky.altitudeMeters = 1.0e9F;
    sky.relativeHumidity = -2.0F;
    sky.aerosolPollution = 4.0F;
    sky = sanitizeSkySettings(sky);
    require(sky.altitudeMeters == 100000.0F &&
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
