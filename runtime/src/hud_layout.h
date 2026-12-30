// Where the HUD's button, heart and rupee groups go on screens wider than 16:9 (aspect.cpp). x is in the 2D port's units: the
// screen is `w` wide around 304. TP HD places a group at a point stretched from the 608-unit layout, and its parts at
// unstretched offsets from there. On a wider screen each part keeps its 16:9 distance from the edge it is nearest to.
#pragma once

namespace hud_layout {
constexpr double kWide = 808;  // 16:9's width
constexpr double kMid = 304;

// where a point at x on the screen would be at 16:9
inline double at_16x9(double x, double w) { return kMid + (x - kMid) * kWide / w; }
// from its place at 16:9 to its place now: the left and right thirds go with their edge
inline double anchor(double x16, double w) {
    const double half = (w - kWide) / 2;
    return x16 < 169.33 ? -half : x16 > 438.67 ? half : 0;
}
// how far a part drawn from a group at `group` moves, when it shows at `shown16` at 16:9
inline double part_shift(double group, double shown16, double w) { return at_16x9(group, w) - group + anchor(shown16, w); }
// The lantern's gauge has a screen of its own. The game puts it `offset` beside the middle of the lantern's picture, where that
// was last drawn, in the 608-unit layout, which the screen then stretches to its width: right only for the picture's own place at
// 16:9. For a picture drawn at `middle`, `moved` from there: the middle to tell the game, so that the gauge moves as far.
inline double gauge_middle(double middle, double moved, double offset, double w) {
    return kMid - offset + (middle - moved + offset - kMid) * kWide / w + moved * 608 / w;
}
// The bar in the top middle (the lantern's oil, magic, air; 'magic_n') is stretched to the screen's width whole: from its x on
// screen to the one that keeps it, ends and all, as at 16:9. Its x scale goes with it, by kWide / w.
inline double middle_bar(double x, double w) { return at_16x9(x, w); }
}  // namespace hud_layout
