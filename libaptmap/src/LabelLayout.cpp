#include "aptmap/LabelLayout.h"

#include <algorithm>
#include <cmath>

namespace aptmap {

LabelBox LabelLayout::box(Vec2 centre, Vec2 textSize) const
{
    const Vec2 pad = padding();
    const Vec2 half{textSize.x * 0.5f + pad.x, textSize.y * 0.5f + pad.y};
    return {centre - half, centre + half};
}

bool LabelLayout::tryPlace(const LabelBox &b)
{
    for (const auto &r : placed_) {
        if (b.min.x < r.max.x && b.max.x > r.min.x && b.min.y < r.max.y && b.max.y > r.min.y) {
            return false;
        }
    }
    placed_.push_back(b);
    return true;
}

LabelFit fitTaxiwayLabels(const MapGeometry &g, const MapLayers &layers, double metresPerPixel, float fontSize,
                          const TextMeasure &measure, double labelSpacingM)
{
    LabelFit fit;
    if (!layers.taxiwayLabels || g.taxiwayLabels.empty() || !(metresPerPixel > 0.0)) {
        return fit;
    }
    // North up, screen y down; the origin does not matter for overlaps
    const auto inv = static_cast<float>(1.0 / metresPerPixel);
    auto screen = [inv](Vec2 p) { return Vec2{p.x * inv, -p.y * inv}; };

    LabelLayout layout(fontSize);
    auto place = [&](Vec2 centre, const std::string &text) {
        return !text.empty() && layout.tryPlace(layout.box(centre, measure(text)));
    };

    // Same order and anchors as drawMap
    if (layers.runways && layers.runwayLabels) {
        const float off = runwayLabelOffset(fontSize);
        for (const auto &r : g.runways) {
            const Vec2 s0 = screen(r.outerEnd(0)), s1 = screen(r.outerEnd(1));
            const Vec2 d = s1 - s0;
            const float len = length(d);
            if (len < 1.0f) {
                continue;
            }
            const Vec2 dir = d * (1.0f / len);
            place(s0 - dir * off, r.names[0]);
            place(s1 + dir * off, r.names[1]);
        }
        for (const auto &h : g.helipads) {
            place(screen(h.centre), h.name);
        }
    }
    for (const auto &l : g.taxiwayLabels) {
        const bool shown = labelSpacingM >= 0.0 ? l.spacingM >= labelSpacingM : taxiwayLabelShown(l, metresPerPixel);
        if (l.text.empty() || !shown) {
            continue;
        }
        if (place(screen(l.pos), l.text)) {
            ++fit.placed;
        } else {
            ++fit.hidden;
        }
    }
    return fit;
}

double readableMetresPerPixel(const MapGeometry &g, const MapLayers &layers, float fontSize,
                              const TextMeasure &measure, double maxHidden)
{
    constexpr double kCoarsest = 19.9; // drawMap shows taxiway labels below 20 m/px
    constexpr double kFinest = 0.3;
    double mpp = kCoarsest;
    for (; mpp > kFinest; mpp *= 0.9) {
        // A fixed set (the widest spacing): the labels added when zooming in
        // further are extras, not what has to be readable
        const LabelFit fit = fitTaxiwayLabels(g, layers, mpp, fontSize, measure, kTaxiLabelMaxSpacingM);
        const int total = fit.placed + fit.hidden;
        if (total == 0) {
            return 0.0;
        }
        if (fit.hidden <= maxHidden * total) {
            return mpp;
        }
    }
    return kFinest;
}

std::optional<float> clearArrowPosition(Vec2 a, Vec2 b, float arrowPx, std::span<const LabelBox> boxes,
                                        float marginPx)
{
    const float len = length(b - a);
    const float half = arrowPx * 0.5f;
    if (len < arrowPx) {
        return std::nullopt;
    }
    auto clear = [&](float t) {
        const Vec2 c = a + (b - a) * t;
        const float r = half + marginPx;
        for (const auto &bx : boxes) {
            if (c.x + r > bx.min.x && c.x - r < bx.max.x && c.y + r > bx.min.y && c.y - r < bx.max.y) {
                return false;
            }
        }
        return true;
    };
    // Steps of a quarter arrow outwards from the middle, both ways
    const float step = std::max(arrowPx * 0.25f, 1.0f) / len;
    const float limit = 0.5f - half / len; // arrow stays within the segment
    for (float d = 0.0f; d <= limit + 1e-6f; d += step) {
        if (clear(0.5f - d)) {
            return 0.5f - d;
        }
        if (d > 0.0f && clear(0.5f + d)) {
            return 0.5f + d;
        }
    }
    return std::nullopt;
}

} // namespace aptmap

