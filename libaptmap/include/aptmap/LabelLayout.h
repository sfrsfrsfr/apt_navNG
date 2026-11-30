#pragma once

// Map label layout without drawing (no UI dependency): label boxes, greedy
// overlap avoidance, and the coarsest scale at which an airport's taxiway
// labels fit. MapRenderer draws with the same boxes and priorities.

#include "aptmap/MapGeometry.h"
#include "aptmap/MapLayers.h"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace aptmap {

struct LabelBox {
    Vec2 min, max; // screen pixels
};

// Greedy placement: a label is accepted only if its box overlaps no box
// accepted before it (earlier labels have priority).
class LabelLayout {
public:
    explicit LabelLayout(float fontSize) : fontSize_(fontSize) {}

    // Box of a label centred at `centre` whose text measures `textSize` px,
    // including the background padding.
    LabelBox box(Vec2 centre, Vec2 textSize) const;
    // Padding between the box edge and the text.
    Vec2 padding() const { return {fontSize_ * 0.3f, fontSize_ * 0.1f}; }
    // True (and the box is kept) if it overlaps no kept box.
    bool tryPlace(const LabelBox &b);

private:
    float                 fontSize_;
    std::vector<LabelBox> placed_;
};

// Screen distance (px) of a runway end's label beyond the threshold.
inline float runwayLabelOffset(float fontSize) { return fontSize * 1.2f; }

// Text size in pixels of a label's text (without padding).
using TextMeasure = std::function<Vec2(const std::string &text)>;

struct LabelFit {
    int placed = 0;
    int hidden = 0; // dropped because they would overlap labels placed before them
};

// Lays out the whole airport north up at `metresPerPixel` in drawMap's order:
// runway and helipad names first (they win overlaps), then taxiway names.
// Counts the taxiway labels only. Taxiway labels are thinned out like
// drawMap's (taxiwayLabelShown at `metresPerPixel`), or - labelSpacingM >= 0 -
// as at a scale whose spacing is labelSpacingM.
LabelFit fitTaxiwayLabels(const MapGeometry &geometry, const MapLayers &layers, double metresPerPixel,
                          float fontSize, const TextMeasure &measure,
                          double labelSpacingM = -1.0);

// Coarsest scale (m/px, north up) at which at most `maxHidden` (fraction) of
// the taxiway labels are hidden by overlaps; searched in 10 % steps between
// the scale where taxiway labels appear at all (20 m/px) and 0.3 m/px. Uses
// the labels shown at the widest spacing (kTaxiLabelMaxSpacingM) at every
// scale: those added when zooming in further need not fit.
// 0 if there are no taxiway labels to show (none in the data, or layer off).
double readableMetresPerPixel(const MapGeometry &geometry, const MapLayers &layers, float fontSize,
                              const TextMeasure &measure, double maxHidden = 0.05);

// Where along the screen segment a..b (fraction 0..1) a direction arrow of
// `arrowPx` (length and width) can sit clear of all `boxes` (with a `marginPx`
// gap): the middle if free, else the free spot closest to it, keeping the
// arrow inside the segment. Unset if the segment has no free spot.
std::optional<float> clearArrowPosition(Vec2 a, Vec2 b, float arrowPx, std::span<const LabelBox> boxes,
                                        float marginPx = 3.0f);

} // namespace aptmap
