#include "Settings.h"

#include "TestUtil.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <sstream>

using namespace aptnav;
using Catch::Approx;

TEST_CASE("settings: defaults survive an empty file", "[settings]")
{
    std::istringstream in("");
    CHECK(readSettings(in) == Settings{});

    // Default transparency: background 90 %, surfaces & labels 40 %
    CHECK(Settings{}.backgroundOpacity == Approx(0.1f));
    CHECK(Settings{}.surfaceOpacity == Approx(0.6f));
}

TEST_CASE("settings: write/read round trip", "[settings]")
{
    Settings s;
    s.windowWidth = 812;
    s.windowHeight = 333;
    s.windowLeft = 7;
    s.windowTop = 1200;
    s.snapMargin = 0;
    s.snapPosition = static_cast<int>(SnapPosition::BottomRight);
    s.enlargeMaxPercent = 65;
    s.keepAspectRatio = false;
    s.autoShow = false;
    s.autoShowSize = AutoShowSize::LastUsed;
    s.backgroundOpacity = 0.25f;
    s.surfaceOpacity = 0.75f;
    s.viewMode = ViewMode::FollowAircraft;
    s.followMetresPerPixel = 0.5f;
    s.headingUp = true;
    s.layers.taxiNetwork = true;
    s.layers.startupLabels = false;
    s.layers.boundary = false;
    s.layers.traffic = false;
    s.enlargedLayers.startupLabels = false; // the two sets are independent
    s.enlargedLayers.taxiNetwork = true;

    std::stringstream io;
    writeSettings(io, s);
    CHECK(readSettings(io) == s);
}

TEST_CASE("settings: unknown keys, junk and invalid values are ignored", "[settings]")
{
    std::istringstream in("# comment\n"
                          "; other comment\n"
                          "no equals sign\n"
                          "unknown_key = 5\n"
                          "window_width = abc\n"
                          "window_height = 12x\n"
                          "snap_margin =   250  \r\n"
                          "heading_up = maybe\n"
                          "layer_lines = off\n"
                          "view_mode = sideways\n"
                          "auto_show_size = huge\n"
                          "surface_opacity = 0.5\n");
    const Settings s = readSettings(in);
    const Settings d;
    CHECK(s.windowWidth == d.windowWidth);
    CHECK(s.windowHeight == d.windowHeight);
    CHECK(s.snapMargin == 250);
    CHECK(s.headingUp == d.headingUp);
    CHECK_FALSE(s.layers.taxiLines); // older key "layer_lines"
    CHECK(s.viewMode == d.viewMode);
    CHECK(s.autoShowSize == d.autoShowSize);
    CHECK(s.surfaceOpacity == Approx(0.5f));
}

TEST_CASE("settings: separate layers for the normal and the enlarged map", "[settings]")
{
    std::istringstream in("layer_parking_labels = 0\nenlarged_layer_boundary = 0\n");
    const Settings s = readSettings(in);
    CHECK_FALSE(s.layers.startupLabels);
    CHECK(s.layers.boundary);
    CHECK_FALSE(s.enlargedLayers.boundary);
    CHECK(s.enlargedLayers.startupLabels); // old files: enlarged map keeps the defaults
    std::ostringstream out;
    writeSettings(out, s);
    CHECK(out.str().find("enlarged_layer_boundary = 0") != std::string::npos);
}

TEST_CASE("settings: auto show size", "[settings]")
{
    CHECK(Settings{}.autoShowSize == AutoShowSize::Normal);
    std::istringstream in("auto_show_size = enlarged\n");
    CHECK(readSettings(in).autoShowSize == AutoShowSize::Enlarged);

    CHECK_FALSE(autoShowEnlarged(AutoShowSize::Normal, true));
    CHECK(autoShowEnlarged(AutoShowSize::Enlarged, false));
    CHECK(autoShowEnlarged(AutoShowSize::LastUsed, true));
    CHECK_FALSE(autoShowEnlarged(AutoShowSize::LastUsed, false));
}

TEST_CASE("settings: values are clamped", "[settings]")
{
    std::istringstream in("window_width = 5\nwindow_height = 99999\nbackground_opacity = 3\n"
                          "surface_opacity = -1\nsnap_margin = -5\nsnap_position = 9\nfollow_metres_per_pixel = 1000\n"
                          "enlarge_max_screen = 5\n");
    const Settings s = readSettings(in);
    CHECK(s.windowWidth == 200);
    CHECK(s.windowHeight == 4000);
    CHECK(s.backgroundOpacity == Approx(1.0f));
    CHECK(s.surfaceOpacity == Approx(0.0f));
    CHECK(s.snapMargin == 0);
    CHECK(s.snapPosition == -1);
    CHECK(s.followMetresPerPixel == Approx(20.0f));
    CHECK(s.enlargeMaxPercent == 30);
}

TEST_CASE("settings: file save and load", "[settings]")
{
    aptnav::test::TempRoot root;
    const auto file = root.path / "AptNavNG.ini";

    Settings s;
    CHECK_FALSE(loadSettings(file, s));   // missing file: unchanged
    CHECK(s == Settings{});

    s.windowWidth = 777;
    s.layers.runways = false;
    REQUIRE(saveSettings(file, s));
    CHECK_FALSE(std::filesystem::exists(root.path / "AptNavNG.ini.tmp"));

    Settings loaded;
    REQUIRE(loadSettings(file, loaded));
    CHECK(loaded == s);

    CHECK_FALSE(saveSettings(root.path / "no" / "such" / "dir" / "x.ini", s));
}

TEST_CASE("settings: window size keeps the aspect ratio", "[settings]")
{
    Settings s;                       // 600 x 450, keep aspect ratio on by default
    REQUIRE(s.keepAspectRatio);
    const double r = 600.0 / 450.0;   // 4:3

    setWindowWidth(s, 800, r);
    CHECK(s.windowWidth == 800);
    CHECK(s.windowHeight == 600);

    setWindowHeight(s, 300, r);
    CHECK(s.windowHeight == 300);
    CHECK(s.windowWidth == 400);

    // Repeated edits do not drift: the ratio comes from the locked value
    for (int w = 401; w < 1400; w += 7) {
        setWindowWidth(s, w, r);
    }
    setWindowWidth(s, 800, r);
    CHECK(s.windowHeight == 600);

    // At the limits both sides stop together instead of distorting the ratio
    setWindowWidth(s, 100000, r);
    CHECK(s.windowHeight <= 4000);
    CHECK(static_cast<double>(s.windowWidth) / s.windowHeight == Approx(r).epsilon(0.002));
    setWindowHeight(s, 1, r);
    CHECK(s.windowWidth >= 200);
    CHECK(s.windowHeight >= 150);
    CHECK(static_cast<double>(s.windowWidth) / s.windowHeight == Approx(r).epsilon(0.01));
}

TEST_CASE("settings: window size without the aspect ratio lock", "[settings]")
{
    Settings s;
    s.keepAspectRatio = false;
    setWindowWidth(s, 1000, 4.0 / 3.0);
    CHECK(s.windowWidth == 1000);
    CHECK(s.windowHeight == 450);     // unchanged
    setWindowHeight(s, 99999, 4.0 / 3.0);
    CHECK(s.windowHeight == 4000);    // plain limits
    CHECK(s.windowWidth == 1000);
}

TEST_CASE("settings: size limits for a locked ratio stay consistent", "[settings]")
{
    for (double r : {200.0 / 4000.0, 0.5, 1.0, 4.0 / 3.0, 16.0 / 9.0, 4000.0 / 150.0}) {
        const SizeLimits l = windowSizeLimits(true, r);
        CHECK(l.minWidth <= l.maxWidth);
        CHECK(l.minHeight <= l.maxHeight);
        CHECK(l.minWidth >= 200);
        CHECK(l.maxWidth <= 4000);
        CHECK(l.minHeight >= 150);
        CHECK(l.maxHeight <= 4000);
    }
    const SizeLimits free = windowSizeLimits(false, 4.0 / 3.0);
    CHECK(free.minWidth == 200);
    CHECK(free.maxHeight == 4000);
}
