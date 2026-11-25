#pragma once

#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>

namespace aptnav::test {

// Temporary X-Plane root with an empty Custom Scenery folder; removed at scope exit.
struct TempRoot {
    std::filesystem::path path;

    TempRoot()
    {
        std::random_device rd;
        path = std::filesystem::temp_directory_path() / ("aptnav_test_" + std::to_string(rd()) + std::to_string(rd()));
        std::filesystem::create_directories(path / "Custom Scenery");
    }
    ~TempRoot()
    {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    TempRoot(const TempRoot &) = delete;
    TempRoot &operator=(const TempRoot &) = delete;

    // Writes a file (binary, content as given) below the root, creating folders.
    std::filesystem::path write(const std::filesystem::path &rel, std::string_view content) const
    {
        const auto file = path / rel;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << content;
        return file;
    }
};

} // namespace aptnav::test
