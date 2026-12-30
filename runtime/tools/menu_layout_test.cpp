// The arithmetic behind the interface on screens of other shapes than 16:9 (runtime/src/hud_layout.h, menu_layout.h) and the
// table of the menus' rules (menu_layout_table.cpp).
#include <array>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <set>
#include <string>

#include "../src/menu_layout.h"
#include "../src/menu_layout_table.h"

using namespace menu_layout;
static int g_failed = 0;
static void check(bool ok, const char* what, double w = 0) {
    if (!ok) std::printf("FAILED: %s (screen %.0f units wide)\n", what, w), g_failed++;
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-3; }

// pieces that follow each other from the screen's left edge to its right one, none turned inside out
static void covers(const std::vector<Strip>& v, double w, bool to_the_edges, const char* what) {
    for (size_t i = 0; i < v.size(); i++) {
        check(v[i].s1 >= v[i].s0 - 1e-6, what, w);
        if (!i) continue;
        // the art goes on where it was; in the screen's middle, where a backdrop's halves meet, at the same place of the other half
        const bool on = near(v[i].p0, v[i - 1].p1), mirrored = near(v[i].s0, kMid) && near(v[i].p0, 2 * kMid - v[i - 1].p1);
        check(near(v[i].s0, v[i - 1].s1) && (on || mirrored), what, w);
    }
    if (to_the_edges) check(near(v.front().s0, kPageL - edge(w)) && near(v.back().s1, kPageL + kWide + edge(w)), what, w);
}

int main() {
    const double shapes[] = {808, 900, 1077, 1300, 1616};  // 16:9, in between (Match Window), 21:9, wider, 32:9
    // the zoomed field map at 16:10 (808 x 498): its frame is 426 layout units wide, drawn at 566
    const double drawn = 426 * 808.0 / 608, game = 426 * (808.0 / 498) / (608.0 / 448);
    check(game < drawn * 0.91, "the fault: the map's rivers ended a tenth early");
    check(std::fabs(map_width(game, 498) - drawn) < 1e-6, "the map is as wide as its frame at 16:10");
    check(std::fabs(map_width(drawn, 448) - drawn) < 1e-6, "and unchanged on a screen 448 high");
    for (double w : shapes) {
        const double half = (w - 808) / 2;
        // the HUD: a button of the group at the upper right (x 647 at 16:9) keeps its distance from the right edge, a heart from
        // the left one, and the middle stays; the group itself was placed at a stretched point
        for (double x16 : {-60.0, 304.0, 647.0}) {
            const double group16 = x16 - 30, group = 304 + (group16 - 304) * w / 808;  // where the game puts the group
            const double now = group + 30 + hud_layout::part_shift(group, x16, w);
            check(near(now, x16 + (x16 < 169 ? -half : x16 > 439 ? half : 0)), "a HUD part keeps its distance from its edge", w);
        }
        // the lantern's gauge by each of the four buttons: the picture's middle, the game's offset for it and the gauge's middle, as
        // recorded at 16:9; then the picture moves with the screen's edge and with its button (hud_buttons.h)
        for (const auto& [picture, offset, gauge] : {std::array{612.15, -78.5, 609.2}, {658.0, -88.0, 657.5}, {595.35, -72.0, 595.5}, {625.5, -72.0, 635.6}})
            for (double button : {0.0, -23.0, 23.0}) {
                auto shown = [&](double middle) { return 304 + (middle + offset - 304) * w / 608; };  // what the game and its screen make of it
                const double moved = half + button;
                check(std::fabs(shown(hud_layout::gauge_middle(picture + moved, moved, offset, w)) - (gauge + moved)) < 0.5, "the gauge stays by its picture", w);
                if (w > 1000) check(shown(picture + moved) > 304 + w / 2, "the fault: it was beyond the screen's edge", w);
            }
        for (double x16 : {224.0, 308.0, 392.0}) {  // the oil bar's left end, middle and right end at 16:9, and where the stretch put them
            const double x = 304 + (x16 - 304) * w / 808;
            check(std::fabs(hud_layout::middle_bar(x, w) - x16) < 1e-6, "the oil bar keeps its 16:9 shape in the middle", w);
        }
        covers(strips(edge(w)), w, true, "a backdrop's strips cover the screen");
        for (const Strip& s : strips(edge(w))) check(near(std::fabs(s.p1 - s.p0), s.s1 - s.s0), "a backdrop is not stretched", w);
        for (const Plain& p : kPlain) {
            const auto v = parts(p, w);
            covers(v, w, true, "a backdrop's parts cover the screen");
            for (int i : {2, 4}) if (w <= 1077) check(v[i].s1 - v[i].s0 >= v[i].p1 - v[i].p0 - 1e-3, "a part does not shrink", w);
            check(near(v[1].s1 - v[1].s0, v[1].p1 - v[1].p0) && near(v[5].s1 - v[5].s0, v[5].p1 - v[5].p0), "the outer parts keep their shape", w);
        }
        for (const Rule& r : rules()) {
            const double d = shift(r, w);
            check(w > 808 || d == 0, "nothing moves at 16:9");
            check(std::fabs(d) <= half + 1e-6, "nothing moves past the screen's edge", w);
        }
    }
    // the page itself at 16:9: one to one
    for (const Strip& s : strips(0)) check(near(s.s0, s.p0) && near(s.s1, s.p1), "16:9 is drawn as it is");
    check(bands(0).size() == 1, "16:9 has no bands");
    covers(bands(25), 808, false, "the bands of a taller screen follow each other");
    check(near(bands(25).front().s0, -25) && near(bands(25).back().s1, 473), "the bands reach a 16:10 screen's top and bottom");
    // the table: names the game can have, and one rule for a pane
    std::set<std::string> seen;
    for (const Rule& r : rules()) {
        const std::string key = std::string(r.screen) + " " + r.pane, pane = r.pane;
        check(seen.insert(key).second, key.c_str());
        check(std::string(r.screen).find(':') != std::string::npos, key.c_str());
        check(pane.size() - (pane.find('/') == std::string::npos ? 0 : pane.find('/') + 1) <= 8, key.c_str());
        check(r.mode != kParts || (r.by >= 0 && r.by < std::size(kPlain)), key.c_str());
        check(r.mode != kEdge || std::fabs(r.by) == 1, key.c_str());
        check(r.mode != kHide, key.c_str());
    }
    check(!rules().empty(), "there are rules");
    if (!g_failed) std::printf("menu layout: %zu rules, all checks passed\n", rules().size());
    return g_failed != 0;
}
