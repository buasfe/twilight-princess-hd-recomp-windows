// Where the menus' pieces go on screens wider (or taller) than 16:9 (aspect.cpp draws with it, and answers the game's position
// queries with it). x is in the 2D port's units: the screen is `w` wide around 304, 808 of it at 16:9 ("the page").
// Everything keeps its 16:9 size and shape. A piece the table names moves with the screen's edges; the rest of a screen stays
// where the page has it, in the middle.
#pragma once
#include <algorithm>
#include <cstring>
#include <vector>

#include "hud_layout.h"

namespace menu_layout {
using hud_layout::kMid;
using hud_layout::kWide;
constexpr double kHigh = 448;               // the page's height
constexpr double kPageL = kMid - kWide / 2;  // its left edge
constexpr double kReach = kWide / 6;          // how far 21:9's edges are from the page's

inline double edge(double w) { return std::max(0.0, (w - kWide) / 2); }  // the screen's edge, from the page's
// The field map's width as the game works it out, layout width x (screen width / height) / (608 / 448), on a screen `high`
// units high, to the width it is drawn at: layout width x screen width / 608.
inline double map_width(double game, double high) { return game * high / kHigh; }
inline double spread(double w) { return std::min(edge(w), kReach); }     // content opens up to 21:9's, and no further

enum Mode {
    kPage,   // stays
    kEdge,   // goes with the screen's edge: by -1 the left one, 1 the right one
    kMove,   // opens up with its half of the page, by a part of `spread`
    kFill,   // stretched to the screen: plain fills and straight lines; by 1: only across, a line that is also in the backdrop
    kArt,    // a backdrop: its outer parts go with the screen's edges, the middle is continued (strips)
    kPaper,  // the same for a sheet that opens up by `spread`
    kParts,  // a backdrop or sheet with a left, a middle and a right part of its own, which open up by `spread` (parts)
    kThere,  // the game puts it at its place on the screen, in a screen of its own (the map's portals)
    kFree,   // the game puts it where a piece shows (cursors): nothing in it is taken for a picture parked beside the page
    kHide,   // for looking at one layer at a time (WWHD_TEST_LAYOUT)
};
struct Rule {
    const char* screen;  // the screen: its top group and that group's first three children, "n_all:bg_n,title_n" (aspect.cpp)
    const char* pane;    // the pane, or "parent/pane"
    Mode mode;
    double by;
};
inline double shift(const Rule& r, double w) { return r.mode == kEdge ? r.by * edge(w) : r.mode == kMove ? r.by * spread(w) : 0; }

// A backdrop wider than its art: the left half of the screen shows the art from its left end, the right half from its right end.
// Past the middle the art turns back at kTurn either side of it, so nothing is stretched, nothing jumps, and the dark ends stay
// at the screen's edges. Pieces are screen intervals and the page x at each of their ends; `out`: how far the art's ends go.
constexpr double kTurn = 135;
struct Strip {
    double s0, s1, p0, p1;
};
inline std::vector<Strip> strips(double out) {
    std::vector<Strip> v;
    double s = kPageL - out, p = kPageL, dir = 1;
    while (s < kMid - 1e-6) {
        const double len = std::min(kMid - s, dir > 0 ? kMid + kTurn - p : p - (kMid - kTurn));
        v.push_back({s, s + len, p, p + dir * len});
        s += len, p += dir * len, dir = -dir;
    }
    for (size_t n = v.size(); n--;) v.push_back({2 * kMid - v[n].s1, 2 * kMid - v[n].s0, 2 * kMid - v[n].p1, 2 * kMid - v[n].p0});
    return v;
}
// Art with something in its middle and at both sides: the parts keep their shape, and what is between them, where the art is
// plain (kPlain, by the rule's `by`), is stretched. So is its rim, when the screen's edges are further out than the parts go.
struct Plain {
    double left0, left1, right0, right1;
};
constexpr Plain kPlain[] = {
    {168, 236, 385, 407},  // the Collection: heart | Link | fused shadow and parchment
    {-20, 210, 398, 600},  // the fish journal: the pages of an open book, whose fold is in the middle
};
inline std::vector<Strip> parts(const Plain& p, double w) {
    const double e = edge(w), d = spread(w), l = kPageL, r = kPageL + kWide, rim = 8;
    std::vector<Strip> v = {{l - e, l + rim - d, l, l + rim}, {l + rim - d, p.left0 - d, l + rim, p.left0}, {p.left0 - d, p.left1, p.left0, p.left1},
                            {p.left1, p.right0, p.left1, p.right0}, {p.right0, p.right1 + d, p.right0, p.right1}, {p.right1 + d, r - rim + d, p.right1, r - rim},
                            {r - rim + d, r + e, r - rim, r}};
    return v;
}
// the same up and down on a taller screen: `e` more above and below the page. Only a narrow rim is stretched.
constexpr double kRim = 16;
inline std::vector<Strip> bands(double e) {
    if (e < 0.5) return {{-1e6, 1e6, -1e6, 1e6}};
    return {{-e, kRim, 0, kRim}, {kRim, kHigh - kRim, kRim, kHigh - kRim}, {kHigh - kRim, kHigh + e, kHigh - kRim, kHigh}};
}
}  // namespace menu_layout
