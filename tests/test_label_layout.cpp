#include "aptmap/LabelLayout.h"

#include <cmath>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace aptmap;
using Catch::Approx;

namespace {

// Fixed-width font: 8 px per character, 12 px high
Vec2 measure(const std::string &text) { return {8.0f * static_cast<float>(text.size()), 12.0f}; }

constexpr float kFont = 12.0f; // padding 3.6 x 1.2 px

// Ten taxiway labels "T0".."T9" in a row, 100 m apart
MapGeometry rowOfLabels()
{
    MapGeometry g;
    for (int i = 0; i < 10; ++i) {
        g.taxiwayLabels.push_back({{static_cast<float>(i) * 100.0f, 0.0f}, "T" + std::to_string(i)});
    }
    return g;
}

} // namespace

TEST_CASE("label layout: box with padding, greedy overlap test", "[labels]")
{
    LabelLayout layout(10.0f); // padding 3 x 1
    const LabelBox b = layout.box({100, 50}, {20, 10});
    CHECK(b.min.x == Approx(87));
    CHECK(b.min.y == Approx(44));
    CHECK(b.max.x == Approx(113));
    CHECK(b.max.y == Approx(56));

    CHECK(layout.tryPlace(b));
    CHECK_FALSE(layout.tryPlace(layout.box({110, 55}, {20, 10}))); // overlaps the first
    CHECK(layout.tryPlace(layout.box({126, 50}, {20, 10})));       // touching edges is fine
}

TEST_CASE("label layout: taxiway labels hidden when the scale is too coarse", "[labels]")
{
    const MapGeometry g = rowOfLabels();
    const MapLayers layers;
    // Box width 2 * 8 + 2 * 3.6 = 23.2 px: fits from 100 m / 23.2 px = 4.31 m/px
    const LabelFit fine = fitTaxiwayLabels(g, layers, 4.0, kFont, measure);
    CHECK(fine.placed == 10);
    CHECK(fine.hidden == 0);
    const LabelFit coarse = fitTaxiwayLabels(g, layers, 5.0, kFont, measure);
    CHECK(coarse.placed + coarse.hidden == 10);
    CHECK(coarse.hidden >= 4); // every other one
}

TEST_CASE("label layout: readable scale is the coarsest step where the labels fit", "[labels]")
{
    const MapGeometry g = rowOfLabels();
    const double mpp = readableMetresPerPixel(g, MapLayers{}, kFont, measure);
    CHECK(mpp <= 100.0 / 23.2);
    CHECK(mpp > 100.0 / 23.2 * 0.9); // 10 % search steps
    CHECK(fitTaxiwayLabels(g, MapLayers{}, mpp, kFont, measure).hidden == 0);
}

TEST_CASE("label layout: runway names win over taxiway names", "[labels]")
{
    MapGeometry g;
    RunwayShape r;
    r.ends = {Vec2{0, 0}, Vec2{1000, 0}};
    r.names = {"09", "27"};
    g.runways.push_back(r);
    // At 1 m/px the "09" label sits 14.4 px west of the threshold
    g.taxiwayLabels.push_back({{-14.4f, 0.0f}, "A"});
    MapLayers layers;
    LabelFit fit = fitTaxiwayLabels(g, layers, 1.0, kFont, measure);
    CHECK(fit.hidden == 1);
    layers.runwayLabels = false;
    fit = fitTaxiwayLabels(g, layers, 1.0, kFont, measure);
    CHECK(fit.placed == 1);
}

TEST_CASE("label layout: no taxiway labels gives no readable scale", "[labels]")
{
    CHECK(readableMetresPerPixel(MapGeometry{}, MapLayers{}, kFont, measure) == 0.0);
    MapLayers off;
    off.taxiwayLabels = false;
    CHECK(readableMetresPerPixel(rowOfLabels(), off, kFont, measure) == 0.0);
}

TEST_CASE("one-way arrow: middle, else the nearest spot clear of labels", "[labels]")
{
    using aptmap::LabelBox;
    using aptmap::clearArrowPosition;
    const aptmap::Vec2 a{0, 0}, b{100, 0};

    auto free = clearArrowPosition(a, b, 9.0f, {});
    REQUIRE(free);
    CHECK(*free == Catch::Approx(0.5f));

    // A label over the middle (x 40..60): the arrow moves just past it
    const LabelBox middle[] = {{{40, -6}, {60, 6}}};
    auto moved = clearArrowPosition(a, b, 9.0f, middle);
    REQUIRE(moved);
    const float cx = *moved * 100.0f;
    CHECK((cx + 4.5f + 3.0f <= 40.0f + 1e-3f || cx - 4.5f - 3.0f >= 60.0f - 1e-3f));
    CHECK(std::abs(cx - 50.0f) < 20.0f); // close to the label, not at a segment end

    // Label off to one side of the line: no effect
    const LabelBox aside[] = {{{40, 20}, {60, 30}}};
    CHECK(*clearArrowPosition(a, b, 9.0f, aside) == Catch::Approx(0.5f));

    // Covered along the whole length, or too short: no arrow
    const LabelBox all[] = {{{-10, -6}, {110, 6}}};
    CHECK_FALSE(clearArrowPosition(a, b, 9.0f, all));
    CHECK_FALSE(clearArrowPosition(a, {6, 0}, 9.0f, {}));

    // The arrow stays inside the segment
    const LabelBox mostly[] = {{{20, -6}, {100, 6}}};
    auto edge = clearArrowPosition(a, b, 9.0f, mostly);
    REQUIRE(edge);
    CHECK(*edge * 100.0f >= 4.5f - 1e-3f);
    CHECK(*edge * 100.0f <= 12.5f + 1e-3f);
}
