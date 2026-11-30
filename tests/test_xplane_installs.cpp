#include "aptdat/XPlaneInstalls.h"

#include "TestUtil.h"
#include "ViewerPrefs.h"

#include <catch2/catch_test_macros.hpp>

namespace fs = std::filesystem;

TEST_CASE("installs: installer list and X-Plane* folders, existing only", "[installs]")
{
    aptnav::test::TempRoot home; // stands in for the home folder
    for (const char *dir : {"X-Plane 12", "X-Plane 12.beta", "Sims/XP11"}) {
        fs::create_directories(home.path / dir / "Resources");
        fs::create_directories(home.path / dir / "Custom Scenery");
    }
    fs::create_directories(home.path / "X-Plane notes"); // no Resources: not an install
    const auto base = fs::weakly_canonical(home.path);
    const auto list = home.write(".x-plane/x-plane_install_12.txt",
                                 base.generic_string() + "/X-Plane 12/\n" +         // trailing slash
                                     base.generic_string() + "/X-Plane 12.0.9/\r\n" + // removed since
                                     base.generic_string() + "/Sims/XP11\n" +          // elsewhere
                                     base.generic_string() + "/X-Plane 12\n");         // duplicate

    const auto found = aptdat::findXPlaneInstalls({list, home.path / "missing.txt"}, {home.path});
    REQUIRE(found.size() == 3);
    CHECK(found[0] == base / "Sims/XP11");
    CHECK(found[1] == base / "X-Plane 12");
    CHECK(found[2] == base / "X-Plane 12.beta");

    CHECK(aptdat::isXPlaneFolder(base / "X-Plane 12"));
    CHECK_FALSE(aptdat::isXPlaneFolder(base / "X-Plane notes"));
}

TEST_CASE("viewer prefs: remembered X-Plane folder", "[installs]")
{
    aptnav::test::TempRoot dir;
    const auto file = dir.path / "config" / "aptnav-viewer.ini";
    CHECK_FALSE(viewer::rememberedXPlaneRoot(file)); // no file yet
    REQUIRE(viewer::rememberXPlaneRoot(dir.path / "X-Plane 12.beta", file)); // creates the folder
    const auto root = viewer::rememberedXPlaneRoot(file);
    REQUIRE(root);
    CHECK(*root == dir.path / "X-Plane 12.beta");
    REQUIRE(viewer::rememberXPlaneRoot(dir.path / "X-Plane 12", file)); // replaced, not appended
    CHECK(*viewer::rememberedXPlaneRoot(file) == dir.path / "X-Plane 12");
}

TEST_CASE("viewer prefs: layer switches kept next to the X-Plane folder", "[installs]")
{
    aptnav::test::TempRoot dir;
    const auto file = dir.path / "aptnav-viewer.ini";
    aptmap::MapLayers layers;
    viewer::rememberedLayers(layers, file); // no file: defaults stay
    CHECK(layers == aptmap::MapLayers{});

    REQUIRE(viewer::rememberXPlaneRoot(dir.path / "X-Plane 12", file));
    layers.boundary = false;
    layers.taxiNetwork = true;
    REQUIRE(viewer::rememberLayers(layers, file));
    CHECK(*viewer::rememberedXPlaneRoot(file) == dir.path / "X-Plane 12"); // kept

    aptmap::MapLayers read;
    viewer::rememberedLayers(read, file);
    CHECK(read == layers);

    REQUIRE(viewer::rememberXPlaneRoot(dir.path / "X-Plane 12.beta", file));
    aptmap::MapLayers again;
    viewer::rememberedLayers(again, file);
    CHECK_FALSE(again.boundary); // the layers survive a new folder choice
    CHECK(again.taxiNetwork);
}

TEST_CASE("viewer prefs: unknown keys, comments and bad values", "[installs]")
{
    aptnav::test::TempRoot dir;
    const auto file = dir.write("aptnav-viewer.ini", "# comment = 1\nlayer.parking = 0\nlayer.runways = maybe\n"
                                                    "future_key = x\n");
    aptmap::MapLayers layers;
    viewer::rememberedLayers(layers, file);
    CHECK_FALSE(layers.startups);
    CHECK(layers.runways); // not 0/1: default kept
    REQUIRE(viewer::rememberLayers(layers, file));
    const auto prefs = viewer::readPrefs(file);
    CHECK(prefs.at("future_key") == "x"); // other keys survive
    CHECK_FALSE(prefs.contains("# comment"));
}

TEST_CASE("installs: sub-folder listing for the folder browser", "[installs]")
{
    aptnav::test::TempRoot dir; // has "Custom Scenery" already
    fs::create_directories(dir.path / "X-Plane 12" / "Resources");
    fs::create_directories(dir.path / "X-Plane 12" / "Global Scenery");
    fs::create_directories(dir.path / "aircraft");
    fs::create_directories(dir.path / ".cache");     // hidden: left out
    dir.write("notes.txt", "not a folder");

    const auto list = aptdat::listSubfolders(dir.path);
    REQUIRE(list.size() == 3);
    CHECK(list[0].name == "aircraft"); // case-insensitive order
    CHECK(list[1].name == "Custom Scenery");
    CHECK(list[2].name == "X-Plane 12");
    CHECK_FALSE(list[0].isXPlane);
    CHECK(list[2].isXPlane);
    CHECK(aptdat::listSubfolders(dir.path / "missing").empty());
}
