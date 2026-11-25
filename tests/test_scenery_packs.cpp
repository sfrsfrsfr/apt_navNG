#include "aptdat/SceneryPacks.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

namespace fs = std::filesystem;
using aptdat::SceneryPack;

namespace {

// Absolute on every platform ("/xp" on Linux/macOS, "C:/xp" style on Windows)
const fs::path kRoot = fs::temp_directory_path().root_path() / "xp";

std::vector<SceneryPack> parse(const std::string &text)
{
    std::istringstream in(text);
    return aptdat::parseSceneryPacks(in, kRoot);
}

fs::path pack(const char *rel)
{
    return (kRoot / rel).lexically_normal();
}

// Temporary X-Plane root, removed at scope exit
struct TempRoot {
    fs::path path;
    TempRoot()
    {
        std::random_device rd;
        path = fs::temp_directory_path() / ("aptnav_test_" + std::to_string(rd()));
        fs::create_directories(path / "Custom Scenery");
    }
    ~TempRoot()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

} // namespace

TEST_CASE("scenery_packs.ini: order, header and global airports position", "[scenery]")
{
    const auto packs = parse(
        "I\n"
        "1000 Version\n"
        "SCENERY\n"
        "\n"
        "SCENERY_PACK Custom Scenery/LFSD/\n"
        "SCENERY_PACK *GLOBAL_AIRPORTS*\n"
        "SCENERY_PACK Custom Scenery/zzz_mesh/\n");

    REQUIRE(packs.size() == 3);
    CHECK(packs[0] == SceneryPack{pack("Custom Scenery/LFSD"), true, false});
    CHECK(packs[1] == SceneryPack{aptdat::globalAirportsPath(kRoot), true, true});
    CHECK(packs[2] == SceneryPack{pack("Custom Scenery/zzz_mesh"), true, false});
    CHECK(packs[0].path.filename() == "LFSD");
}

TEST_CASE("scenery_packs.ini: disabled packs", "[scenery]")
{
    const auto packs = parse(
        "SCENERY_PACK_DISABLED Custom Scenery/simHeaven_X-World_Europe-1-vfr/\n"
        "SCENERY_PACK_DISABLED *GLOBAL_AIRPORTS*\n");

    REQUIRE(packs.size() == 2);
    CHECK_FALSE(packs[0].enabled);
    CHECK(packs[0].path == pack("Custom Scenery/simHeaven_X-World_Europe-1-vfr"));
    CHECK(packs[1].isGlobalAirports);
    CHECK_FALSE(packs[1].enabled);
}

TEST_CASE("scenery_packs.ini: paths with spaces and non-ASCII names", "[scenery]")
{
    const auto packs = parse(
        "SCENERY_PACK Custom Scenery/My Airport Pack/\n"
        "SCENERY_PACK Custom Scenery/Z\xC3\xBCrich EDDF/\n");   // "Zürich EDDF" in UTF-8

    REQUIRE(packs.size() == 3);
    CHECK(packs[0].path.filename() == "My Airport Pack");
    CHECK(packs[1].path.filename().u8string() == u8"Zürich EDDF");
}

TEST_CASE("scenery_packs.ini: no *GLOBAL_AIRPORTS* appends it last", "[scenery]")
{
    const auto packs = parse("SCENERY_PACK Custom Scenery/A/\n");
    REQUIRE(packs.size() == 2);
    CHECK(packs.back() == SceneryPack{aptdat::globalAirportsPath(kRoot), true, true});

    const auto empty = parse("");
    REQUIRE(empty.size() == 1);
    CHECK(empty[0].isGlobalAirports);
}

TEST_CASE("scenery_packs.ini: CRLF, BOM, trailing whitespace, missing final newline", "[scenery]")
{
    const auto packs = parse(
        "\xEF\xBB\xBFI\r\n"
        "1000 Version\r\n"
        "SCENERY\r\n"
        "\r\n"
        "SCENERY_PACK Custom Scenery/A/  \r\n"
        "SCENERY_PACK *GLOBAL_AIRPORTS*\r\n"
        "SCENERY_PACK Custom Scenery/B/");

    REQUIRE(packs.size() == 3);
    CHECK(packs[0].path == pack("Custom Scenery/A"));
    CHECK(packs[1].isGlobalAirports);
    CHECK(packs[2].path == pack("Custom Scenery/B"));
}

TEST_CASE("scenery_packs.ini: absolute paths and junk lines", "[scenery]")
{
    const fs::path elsewhere = kRoot.root_path() / "data" / "scenery" / "Ortho4XP_+48+011";
    const auto packs = parse(
        "SCENERY_PACK " + elsewhere.generic_string() + "/\n"
        "SCENERY_PACK \n"
        "SCENERY_PACKFOO bar\n"
        "# comment\n");

    REQUIRE(packs.size() == 2);
    CHECK(packs[0].path == elsewhere.lexically_normal());
    CHECK(packs[1].isGlobalAirports);
}

TEST_CASE("readSceneryPacks reads the ini from Custom Scenery", "[scenery]")
{
    TempRoot root;
    {
        std::ofstream ini(root.path / "Custom Scenery" / "scenery_packs.ini", std::ios::binary);
        ini << "I\n1000 Version\nSCENERY\n\nSCENERY_PACK Custom Scenery/B/\nSCENERY_PACK *GLOBAL_AIRPORTS*\n";
    }

    const auto packs = aptdat::readSceneryPacks(root.path);
    REQUIRE(packs.size() == 2);
    CHECK(packs[0].path == (root.path / "Custom Scenery" / "B").lexically_normal());
    CHECK(packs[1].isGlobalAirports);
}

TEST_CASE("readSceneryPacks without ini lists Custom Scenery folders", "[scenery]")
{
    TempRoot root;
    fs::create_directories(root.path / "Custom Scenery" / "beta");
    fs::create_directories(root.path / "Custom Scenery" / "Alpha");
    std::ofstream(root.path / "Custom Scenery" / "readme.txt") << "not a pack";

    const auto packs = aptdat::readSceneryPacks(root.path);
    REQUIRE(packs.size() == 3);
    CHECK(packs[0].path.filename() == "Alpha");
    CHECK(packs[1].path.filename() == "beta");
    CHECK(packs[2] == SceneryPack{aptdat::globalAirportsPath(root.path), true, true});
}

TEST_CASE("readSceneryPacks with no Custom Scenery folder", "[scenery]")
{
    const auto packs = aptdat::readSceneryPacks(kRoot / "does-not-exist");
    REQUIRE(packs.size() == 1);
    CHECK(packs[0].isGlobalAirports);
}
