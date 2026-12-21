#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace rage::atmosphere {

struct RawNoiseTexture3D {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t depth = 0;
    std::uint32_t channels = 0;
    std::vector<std::uint8_t> texels;

    [[nodiscard]] std::size_t expectedByteCount() const {
        if (width == 0 || height == 0 || depth == 0 || channels == 0 || channels > 4) {
            throw std::invalid_argument("Noise texture dimensions and channel count must be valid.");
        }

        std::uint64_t count = width;
        for (const std::uint32_t factor : {height, depth, channels}) {
            if (count > std::numeric_limits<std::uint64_t>::max() / factor) {
                throw std::overflow_error("Noise texture byte count overflow.");
            }
            count *= factor;
        }

        if (count > std::numeric_limits<std::size_t>::max()) {
            throw std::overflow_error("Noise texture exceeds this platform's addressable size.");
        }
        return static_cast<std::size_t>(count);
    }

    [[nodiscard]] static RawNoiseTexture3D load(
        const std::filesystem::path& path,
        std::uint32_t width,
        std::uint32_t height,
        std::uint32_t depth,
        std::uint32_t channels,
        std::size_t maximumBytes = 64u * 1024u * 1024u) {

        RawNoiseTexture3D result{width, height, depth, channels, {}};
        const std::size_t expected = result.expectedByteCount();
        if (expected > maximumBytes) {
            throw std::runtime_error("Noise texture exceeds the configured memory budget: " + path.string());
        }

        std::error_code ec;
        const std::uintmax_t actual = std::filesystem::file_size(path, ec);
        if (ec) {
            throw std::runtime_error("Unable to read noise texture file size: " + path.string());
        }
        if (actual != expected) {
            throw std::runtime_error(
                "Noise texture has an unexpected byte count: " + path.string() +
                " (expected " + std::to_string(expected) +
                ", got " + std::to_string(actual) + ").");
        }

        std::ifstream input(path, std::ios::binary);
        if (!input) {
            throw std::runtime_error("Unable to open noise texture: " + path.string());
        }

        result.texels.resize(expected);
        input.read(reinterpret_cast<char*>(result.texels.data()),
                   static_cast<std::streamsize>(result.texels.size()));
        if (!input || input.gcount() != static_cast<std::streamsize>(result.texels.size())) {
            throw std::runtime_error("Noise texture read was incomplete: " + path.string());
        }
        return result;
    }
};

} // namespace rage::atmosphere
