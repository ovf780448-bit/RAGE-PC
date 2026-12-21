#include "atmosphere/RawNoiseTexture3D.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
void writeBytes(const std::filesystem::path& path, const std::vector<unsigned char>& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
}

int main() {
    const auto path = std::filesystem::temp_directory_path() / "rage_cloud_noise_test.bin";
    writeBytes(path, {0, 32, 64, 96, 128, 160, 192, 255});

    const auto loaded = rage::atmosphere::RawNoiseTexture3D::load(path, 2, 1, 1, 4);
    assert(loaded.width == 2);
    assert(loaded.channels == 4);
    assert(loaded.texels.size() == 8);
    assert(loaded.texels.front() == 0);
    assert(loaded.texels.back() == 255);

    bool rejectedWrongSize = false;
    try {
        (void)rage::atmosphere::RawNoiseTexture3D::load(path, 2, 2, 1, 4);
    } catch (const std::runtime_error&) {
        rejectedWrongSize = true;
    }
    assert(rejectedWrongSize);

    bool rejectedBudget = false;
    try {
        (void)rage::atmosphere::RawNoiseTexture3D::load(path, 2, 1, 1, 4, 4);
    } catch (const std::runtime_error&) {
        rejectedBudget = true;
    }
    assert(rejectedBudget);

    bool rejectedDimensions = false;
    try {
        (void)rage::atmosphere::RawNoiseTexture3D::load(path, 0, 1, 1, 4);
    } catch (const std::invalid_argument&) {
        rejectedDimensions = true;
    }
    assert(rejectedDimensions);

    std::filesystem::remove(path);
    std::cout << "Raw cloud-noise texture validation tests passed.\n";
    return 0;
}
