// Aspect ratio of the TV picture (aspect.h). TP HD keeps the Wii version's wide screen: setTvSize (02AEC704)
// takes the screen size from l_tvSize (100A4CE4, u16 pairs: {608, 448} and the wide {808, 448}, 808/448 being
// its 16:9) and derives the 3D aspect (1012B374, read by the camera) and the 2D bounds the HUD anchors to (minX
// = -(width - 608) / 2, ...). For another aspect the wide entry is made wider (or, for narrower screens, taller)
// and setTvSize recomputes them (then dMeter2Info_onWide2D, 02A387B4, as onWide does); the screen-shaped render
// targets get as much wider or taller (gfx/metal_surfaces.mm), so the game draws the new shape and lays out its
// HUD to its edges.
#include "aspect.h"
#include "hud_buttons.h"
#include "hud_layout.h"
#include "menu_layout.h"
#include "menu_layout_table.h"
#include "button_glyphs.h"
#include "button_prompts.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "interp.h"
#include "overlay/hostui.h"
#include "runtime.h"
#include "ui_dump.h"

namespace aspect {
constexpr int kWideW = 808;                 // l_tvSize's 16:9 width
constexpr uint32_t kTvSize = 0x100A4CE4;  // l_tvSize
namespace {
constexpr float kBase = 16.0f / 9.0f;
constexpr uint32_t kSetTvSize = 0x02AEC704, kOnWide2D = 0x02A387B4;
constexpr int kWideH = 448;
int env_mode() {
    const char* e = getenv("WWHD_ASPECT");
    if (!e) return kOriginal;
    if (!strcmp(e, "window")) return kWindow;
    if (!strcmp(e, "16:10")) return k16x10;
    if (!strcmp(e, "21:9")) return k21x9;
    if (!strcmp(e, "32:9")) return k32x9;
    return kOriginal;
}
std::atomic<int> g_mode{env_mode()};
std::atomic<float> g_window{kBase};
std::atomic<float> g_game{kBase};  // the aspect the game draws with (set on the main thread)
std::atomic<uint64_t> g_swaps{0};
float g_applied = 0;  // main thread: the requested aspect setTvSize last ran for (0: run it again)
}  // namespace

const char* mode_name(int m) {
    static const char* n[kModes] = {"16:9 (original)", "Match window", "16:10", "21:9", "32:9", "custom"};
    return m >= 0 && m < kModes ? n[m] : "?";
}
float mode_value(int m) {
    switch (m) {
    case kOriginal: return kBase;
    case k16x10: return 16.0f / 10.0f;
    case k21x9: return 64.0f / 27.0f;
    case k32x9: return 32.0f / 9.0f;
    default: return 0;
    }
}
int mode() { return g_mode; }
void set_mode(int m) {
    if (m < kOriginal || m > k32x9) m = kOriginal;
    if (g_mode.exchange(m) != m) LOG("[aspect] %s", mode_name(m));
}
void set_window_aspect(float a) {
    if (a > 0.5f && a < 8.0f) g_window = a;
}
float requested() { return mode() == kWindow ? g_window.load() : mode_value(mode()); }
float on_swap() {
    g_swaps.fetch_add(1, std::memory_order_relaxed);
    return g_game;
}
float game() { return g_game; }
uint64_t game_frame() { return g_swaps.load(std::memory_order_relaxed); }
void ss_reset() { g_applied = 0; }

// main01's frame loop (interp.cpp, logic passes): a changed aspect gives the game a wider or taller wide screen
void service(Cpu* c) {
    const float want = requested();
    if (want == g_applied) return;
    int w = kWideW, h = kWideH;
    if (want >= kBase) w = (int)std::lround(kWideW * want / kBase);
    else h = (int)std::lround(kWideH * kBase / want);
    st16(kTvSize + 4, (uint16_t)w);
    st16(kTvSize + 6, (uint16_t)h);
    guest_call(c, kSetTvSize, {});
    // The TV minimap's top-left (dMeterMap's draw, 02A52C00: a function static at 10169504, set from 1009B16C on its
    // first draw, guard 10169510) is a 16:9 layout position: it moves out with the left edge (J2DPane's cull test
    // below lets it).
    stf32(0x10169504, ldf32(0x1009B16C) - (w - kWideW) / 2.0);
    stf32(0x10169508, ldf32(0x1009B170));
    st32(0x10169510, 1);
    guest_call(c, kOnWide2D, {});  // dMeter2Info_onWide2D, as onWide() calls after setTvSize: the HUD lays out again
    g_applied = want;
    g_game = kBase * (float(w) / kWideW) * (float(kWideH) / h);
    LOG("[aspect] %.4f: the game's wide screen is %dx%d", g_game.load(), w, h);
}

}  // namespace aspect

// J2DPane::draw (02B34334). TP HD stretches each 2D screen, laid out in the Wii's 608 units, to the screen's width
// (a root pane's x by ortho width / 608 about x = 304) and undoes it for panes whose user tag is 'n_43'. What it
// draws comes out right only at 16:9 (808 units wide). On a wider screen:
// - the HUD (the meter's draw, dMeter2Draw_c::draw 02A31164..02A32000) keeps to the screen's edges: stretched text,
//   and the D-pad's labels, are drawn narrow so that 16:9's stretch gives them their shape (their own x scaled back
//   to that stretch, 808 / width, around their position; a label keeps its 16:9 offset from the D-pad), and the
//   HUD's groups (the 'n_43' panes in the meter's n_base: hearts, rupees, the X/Y/A/B cluster, ...), which hold
//   their parts as unstretched offsets from a stretched point, have each part keep its 16:9 distance from the edge
//   it is nearest to (left or right third), or from the center;
// - every other screen on the TV (menus, messages, the title) is laid out as at 16:9 in the middle, "the page": the root's
//   stretch is narrowed to 16:9's around the center, and a 'n_43' pane's undoing of it with it. menu_layout_table.h then
//   opens the menus up to the screen's shape: title plates, button hints and side panels go with the screen's edges, plain
//   fills and lines are stretched, and backdrops are continued to the edges in strips, undistorted (menu_layout.h). Both
//   halves of a page-high backdrop are recognized in any screen. Pictures beside the page stay beside the screen.
//   The game's position queries (02A95A78) get the answer 16:9 would, moved as the draw moves the pane, so that what it
//   places by them (cursors, glows, 3D models, map markers) is where the piece shows. A screen whose root is 'n_43'
//   itself (the third-person crosshair) is never stretched and is left as it is.
// The GamePad's screens are left alone.
namespace {
constexpr uint32_t kN43 = 0x6E5F3433;  // 'n_43': HD undoes the stretch for this pane
enum Screen { kMenu, kHud, kGamePad };
int g_screen = kMenu;  // the screen being drawn, from its root's caller
int g_full = 0;        // > 0: inside a pane drawn at the full stretch (a menu's fill)
bool g_free = false;   // inside a kFree pane
double g_moved = 0, g_raised = 0;  // how far the pieces being drawn are moved from the page, across and down
bool g_dialogue_glow = false;
struct Drawing {
    int screen;
    uint64_t frame;
};
std::unordered_map<uint32_t, Drawing> g_screens;  // root pane -> how and when it was last drawn
// The dungeon map is drawn on the TV and then again for the GamePad: what it asks in between is for the TV.
void drawn_as(uint32_t root, int screen) {
    const uint64_t now = aspect::game_frame();
    const auto it = g_screens.find(root);
    if (screen == kGamePad && it != g_screens.end() && it->second.screen != kGamePad && now - it->second.frame < 30) return;
    g_screens[root] = {screen, now};
}
int drawn_on(uint32_t root, int unknown) {
    const auto it = g_screens.find(root);
    return it == g_screens.end() ? unknown : it->second.screen;
}

int screen_of(uint32_t sp) {  // the callers' return addresses, up the stack's back chain
    for (int i = 0; i < 8 && (sp = ld32(sp)); i++) {
        const uint32_t lr = ld32(sp + 4);
        if (lr == 0x02AEC510) return kGamePad;  // the painter's call into HD's GamePad drawing
        if (lr >= 0x02A31164 && lr < 0x02A32000) return kHud;
    }
    return kMenu;
}
// the x range of a pane's shown pictures and text at 16:9, from its own x there (offsets only; the HUD's parts are
// unscaled; hidden ones are often parked off screen)
void content_x(uint32_t p, double x, double& lo, double& hi, int depth = 0) {
    if (!ld8(p + 0xA8)) return;                                                     // mVisible
    if (ld32(p + 4) >> 8 != 0x50414E) lo = std::min(lo, x), hi = std::max(hi, x);  // not a plain 'PAN' pane
    if (depth < 4)
        for (uint32_t l = ld32(p + 0xD4); l; l = ld32(l + 0xC)) content_x(ld32(l), x + ldf32(ld32(l) + 0x54), lo, hi, depth + 1);
}
uint32_t parent_of(uint32_t pane) {
    const uint32_t list = pane ? ld32(pane + 0xE4) : 0;
    return list ? ld32(list + 0xC) : 0;
}
bool unstretched(uint32_t p) {
    for (; p; p = parent_of(p))
        if (ld32(p + 20) == kN43) return true;
    return false;
}
bool hud_group(uint32_t p) {  // the meter's groups: 'n_43' panes in its n_base
    const uint32_t parent = parent_of(p);
    return parent && ld32(p + 20) == kN43 && ld64(parent + 8) == 0x6E5F62617365ULL;
}
bool dpad_group(uint32_t p) { return p && ld64(p + 8) == 0x6A756A695F6EULL; }  // juji_n: the D-pad and its labels

bool screen_coordinates(uint32_t caller) {
    // Map geometry queries with screen-space consumers, verified against the
    // USA v81 map render paths. Ordinary J2D layout uses the getter as-is.
    return (caller >= 0x029506E0 && caller <= 0x0295EDA4) ||  // map panes, including GamePad variants
           (caller >= 0x029BDF54 && caller <= 0x029C1410) ||  // dungeon map screen geometry
           caller == 0x029C5B60 || caller == 0x029C5B80 ||  // dungeon map clip corners
           caller == 0x029C67D0 ||  // the picture of its rooms
           (caller >= 0x029DF48C && caller <= 0x029E25C8) ||  // field map positions and clip (its area under the cursor, 029DB410, is asked in the other)
           (caller >= 0x029BA760 && caller <= 0x029BBC00) ||  // the Collection's 3D models
           (caller >= 0x02937728 && caller < 0x029377D8) ||   // the quest log's fused shadow
           (caller >= 0x02A3F84C && caller <= 0x02A3FEB0);    // where the middle prompt's buttons and labels rest (dMeterButton)
}

// a menu screen's rules (menu_layout_table.h)
struct PaneRule {
    uint64_t parent, pane;
    const menu_layout::Rule* rule;
};
uint64_t name_key(const char* s, size_t n) {  // a pane's name as the pane holds it
    uint64_t k = 0;
    while (n--) k = k << 8 | (uint8_t)*s++;
    return k;
}
const std::unordered_map<std::string, std::vector<PaneRule>>& rule_table() {
    static const auto table = [] {
        std::unordered_map<std::string, std::vector<PaneRule>> t;
        for (const menu_layout::Rule& r : menu_layout::rules()) {
            const char* slash = strchr(r.pane, '/');
            const char* name = slash ? slash + 1 : r.pane;
            t[r.screen].push_back({slash ? name_key(r.pane, slash - r.pane) : 0, name_key(name, strlen(name)), &r});
        }
        return t;
    }();
    return table;
}
const std::vector<PaneRule>* rules_of(uint32_t root) {
    const auto it = rule_table().find(aspect::screen_name(root));
    return it == rule_table().end() ? nullptr : &it->second;
}
const menu_layout::Rule* rule_of(const std::vector<PaneRule>* rules, uint32_t pane) {
    if (!rules) return nullptr;
    const uint64_t name = ld64(pane + 8);
    for (const PaneRule& r : *rules)
        if (r.pane == name && (!r.parent || r.parent == ld64(parent_of(pane) + 8))) return r.rule;
    return nullptr;
}
const std::vector<PaneRule>* g_rules = nullptr;  // the screen being drawn's
}  // namespace

std::string aspect::screen_name(uint32_t root) {
    auto name = [](uint32_t pane) {
        std::string s;
        for (int i = 0; i < 8; i++)
            if (const char ch = (char)ld8(pane + 8 + i)) s += ch;
        return s;
    };
    const uint32_t list = ld32(root + 0xD4), body = list ? ld32(list) : 0, first = body ? ld32(body + 0xD4) : 0;
    if (!first) return "";
    const uint32_t top = ld32(first);
    std::string s = name(top) + ":";
    int n = 0;
    for (uint32_t l = ld32(top + 0xD4); l && n < 3; l = ld32(l + 0xC), n++) s += (n ? "," : "") + name(ld32(l));
    return s;
}

extern "C" void f_02B34334_orig(Cpu* c);
extern "C" void f_02B433DC_orig(Cpu* c);
void aspect::draw_dialogue_glow(Cpu* c) {
    const bool outer = g_dialogue_glow;
    g_dialogue_glow = true;
    f_02B433DC_orig(c);
    g_dialogue_glow = outer;
}

namespace {
// how far a part of one of the HUD's groups moves (hud_layout.h); gx: the group's x on screen
double hud_part_shift(uint32_t part, double gx, double w) {
    const double x16 = hud_layout::at_16x9(gx, w) + ldf32(part + 0x54);  // the group is unscaled
    double lo = 1e9, hi = -1e9;
    content_x(part, x16, lo, hi);
    return hud_layout::part_shift(gx, lo <= hi ? (lo + hi) / 2 : x16, w);
}
// the same for the button at `pane` or above it, 0 outside the groups: the matrices still hold the last draw's stretch
double hud_button_shift(uint32_t pane, double w) {
    for (uint32_t group; (group = parent_of(pane)); pane = group)
        if (hud_group(group)) {
            const uint32_t base = parent_of(group);
            return hud_part_shift(pane, ldf32(base + 0x84) + ldf32(base + 0x78) * ldf32(group + 0x54), w);
        }
    return 0;
}
using Saved = std::vector<std::pair<uint32_t, uint32_t>>;  // (address, word) to put back after a draw, last first

// The HUD's buttons where the player's controller has them (hud_buttons.h): the button, its item, its action's name and the
// pictures that stand there as a wolf move together. The rest (R, the D-pad) stays.
hud_buttons::Places g_places = hud_buttons::places({hud_buttons::kEast, hud_buttons::kSouth, hud_buttons::kNorth, hud_buttons::kWest});
bool g_own_buttons = false;  // the pictures are ours, not the game's
void find_places() {  // before a HUD screen is drawn
    namespace im = input_map;
    using namespace hud_buttons;
    const im::Mapping m = im::current();
    const auto style = button_prompts::style(m, button_prompts::active_device().family);
    g_own_buttons = style != button_prompts::Style::Original;
    if (style == button_prompts::Style::Original || style == button_prompts::Style::Keyboard) {
        g_places = places({kEast, kSouth, kNorth, kWest});
        return;
    }
    auto place = [&](int action) { return m.pad[action] >= im::kPadA && m.pad[action] <= im::kPadY ? Place(m.pad[action] - im::kPadA) : kElsewhere; };
    g_places = places({place(im::kA), place(im::kB), place(im::kX), place(im::kY)});
}
int button_of(uint32_t pane) {  // the action a pane of the HUD belongs to (hud_buttons::Action), -1: none
    static const std::unordered_map<uint64_t, int> panes = [] {
        std::unordered_map<uint64_t, int> t;
        auto add = [&](int action, std::initializer_list<const char*> names) { for (const char* n : names) t[name_key(n, strlen(n))] = action; };
        add(hud_buttons::kA, {"do_btn_n", "abtn_n"});
        add(hud_buttons::kB, {"atkBtn_n", "item_3_n", "b_light", "b_light2", "WolfAtk", "WolfAtk2", "bbtn_n"});
        add(hud_buttons::kX, {"itmBtn_1", "item_1_n", "x_light", "itemBox1", "smell", "xbtn_n", "x_text_n", "fx_textn"});
        add(hud_buttons::kY, {"itmBtn_2", "item_2_n", "j_light", "itemBox2", "WolfDig", "WolfDig2", "y_text_n", "fy_textn"});
        return t;
    }();
    const auto it = panes.find(ld64(pane + 8));
    if (it == panes.end()) return -1;
    for (uint32_t p = parent_of(pane); p; p = parent_of(p))
        if (ld64(p + 8) == 0x636F6E745F6EULL) return it->second;  // in the buttons' group, cont_n
    return -1;
}
// the longest line, in letters, of the action's name shown in abtn_n or bbtn_n (0: none)
int label_letters(uint32_t pane) {
    int longest = 0;
    for (uint32_t g = ld32(pane + 0xD4); g; g = ld32(g + 0xC)) {
        const uint32_t group = ld32(g);
        if (!ld8(group + 0xA8)) continue;
        for (uint32_t l = ld32(group + 0xD4); l; l = ld32(l + 0xC)) {
            const uint32_t box = ld32(l), text = ld32(box + 4) >> 8 == 0x544258 ? ld32(box + 0x11C) : 0;
            for (int i = 0, n = 0; text && i < 256; i++) {
                const uint8_t ch = ld8(text + i);
                if (!ch) break;
                if (ch == '\n') n = 0;
                else if ((ch & 0xC0) != 0x80) longest = std::max(longest, ++n);
            }
        }
    }
    return longest;
}
// how far the button that `pane` is part of has moved
hud_buttons::Point button_moved(uint32_t pane) {
    for (; pane; pane = parent_of(pane))
        if (const int a = button_of(pane); a >= 0) return hud_buttons::shift(g_places, hud_buttons::Action(a));
    return {0, 0};
}
using Drawn = double[2][4];  // a pane's x and y on the page, from its own (its global matrix, before the draw makes it)
void drawn_matrix(uint32_t pane, uint32_t parent, Drawn& g) {
    const uint32_t m = parent + 0x78, l = pane + 0x48;
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 4; j++) {
            g[i][j] = j == 3 ? ldf32(m + 16 * i + 12) : 0;
            for (int n = 0; n < 3; n++) g[i][j] += ldf32(m + 16 * i + 4 * n) * ldf32(l + 16 * n + 4 * j);
        }
}
// A backdrop's picture, drawn in the strips of menu_layout.h: each is the same picture with another box, and the texture
// coordinates (s16 / 256: top left, top right, bottom left, bottom right) and corner colors its art has there.
// False if the picture is turned: not drawn.
bool draw_strips(Cpu* c, uint32_t pane, uint32_t parent, const std::vector<menu_layout::Strip>& across, double tall) {
    Drawn g;
    drawn_matrix(pane, parent, g);
    const double bx[2] = {ldf32(pane + 0x18), ldf32(pane + 0x20)}, by[2] = {ldf32(pane + 0x1C), ldf32(pane + 0x24)};
    if (std::fabs(g[0][1] * (by[1] - by[0])) > 0.5 || std::fabs(g[1][0] * (bx[1] - bx[0])) > 0.5 || !g[0][0] || !g[1][1]) return false;
    const double px[2] = {g[0][0] * bx[0] + g[0][3], g[0][0] * bx[1] + g[0][3]}, py[2] = {g[1][1] * by[0] + g[1][3], g[1][1] * by[1] + g[1][3]};
    if (px[0] == px[1] || py[0] == py[1]) return false;
    // a half that ends a few units off the page's edge or middle (the options' is 5 short of the right one) is drawn to it
    double art[2] = {px[0], px[1]};
    for (double& x : art)
        for (double end : {menu_layout::kPageL, menu_layout::kMid, menu_layout::kPageL + menu_layout::kWide})
            if (std::fabs(px[0] - px[1]) > 330 && std::fabs(x - end) < 6) x = end;
    struct Piece {
        double box[2], at[2];  // the box's two ends, and how far along the picture they show
    };
    auto pieces = [](const std::vector<menu_layout::Strip>& strips, const double* p, double scale, double offset) {
        std::vector<Piece> v;
        const double lo = std::min(p[0], p[1]), hi = std::max(p[0], p[1]);
        for (menu_layout::Strip s : strips) {
            const double d = (s.p1 - s.p0) / (s.s1 - s.s0);
            double a = std::max(std::min(s.p0, s.p1), lo), b = std::min(std::max(s.p0, s.p1), hi);
            if (b - a < 1e-3) continue;
            if (d < 0) std::swap(a, b);
            double s0 = s.s0 + (a - s.p0) / d, s1 = s.s0 + (b - s.p0) / d;
            if (scale < 0) std::swap(s0, s1), std::swap(a, b);
            v.push_back({{(s0 - offset) / scale, (s1 - offset) / scale}, {(a - p[0]) / (p[1] - p[0]), (b - p[0]) / (p[1] - p[0])}});
        }
        return v;
    };
    const auto xs = pieces(across, art, g[0][0], g[0][3]), ys = pieces(menu_layout::bands(tall), py, g[1][1], g[1][3]);
    uint32_t box[4], uv[4], color[4], r[32];
    for (int i = 0; i < 4; i++) box[i] = ld32(pane + 0x18 + 4 * i), uv[i] = ld32(pane + 0x102 + 4 * i), color[i] = ld32(pane + 0x130 + 4 * i);
    const uint32_t children = ld32(pane + 0xD4), lr = (uint32_t)c->lr;
    memcpy(r, c->r, sizeof r);
    size_t left = xs.size() * ys.size();
    for (const Piece& y : ys)
        for (const Piece& x : xs) {
            for (int i = 0; i < 4; i++) {
                const double u = x.at[i & 1], v = y.at[i >> 1];
                auto mix = [&](double tl, double tr, double bl, double br) { return (tl * (1 - u) + tr * u) * (1 - v) + (bl * (1 - u) + br * u) * v; };
                for (int n = 0; n < 2; n++) {
                    auto t = [&](int corner) { return (double)(int16_t)(uv[corner] >> (n ? 0 : 16)); };
                    st16(pane + 0x102 + 4 * i + 2 * n, (uint16_t)(int16_t)std::lround(mix(t(0), t(1), t(2), t(3))));
                }
                for (int n = 0; n < 4; n++) {
                    auto t = [&](int corner) { return (double)(color[corner] >> (24 - 8 * n) & 255); };
                    st8(pane + 0x130 + 4 * i + n, (uint8_t)std::lround(mix(t(0), t(1), t(2), t(3))));
                }
            }
            stf32(pane + 0x18, x.box[0]), stf32(pane + 0x20, x.box[1]);
            stf32(pane + 0x1C, y.box[0]), stf32(pane + 0x24, y.box[1]);
            st32(pane + 0xD4, --left ? 0 : children);  // what is on it, once
            memcpy(c->r, r, sizeof r);
            c->lr = lr;
            f_02B34334_orig(c);
        }
    for (int i = 0; i < 4; i++) st32(pane + 0x18 + 4 * i, box[i]), st32(pane + 0x102 + 4 * i, uv[i]), st32(pane + 0x130 + 4 * i, color[i]);
    st32(pane + 0xD4, children);
    return true;
}
// a pane (not a root) drawn for the TV's shape, with what it changed in `saved`
void draw_wide(Cpu* c, uint32_t pane, uint32_t ctx, uint32_t parent, Saved& saved) {
    if (ld32(ctx + 0xB8) != 0x100AA998) return f_02B34334_orig(c);  // not a J2DOrthoGraph
    const double x0 = ldf32(ctx + 0xBC), w = ldf32(ctx + 0xC4) - x0, k = aspect::kWideW / w, mid = x0 + w / 2;
    const double tall = (ldf32(ctx + 0xC8) - ldf32(ctx + 0xC0) - menu_layout::kHigh) / 2;  // more above and below than 16:9
    const bool wide = k <= 0.999;
    if ((!wide && (tall < 0.5 || g_screen != kMenu)) || g_screen == kGamePad) return f_02B34334_orig(c);
    if (k > 1.001) return f_02B34334_orig(c);  // the GamePad's 640 x 480, for the pages it shares with the TV's screens
    const uint32_t kind = ld32(pane + 4) >> 8;
    const bool text = kind == 0x544258;  // 'TBX'
    auto set = [&](uint32_t a, double v) { saved.push_back({a, ld32(a)}); stf32(a, v); };
    auto squeeze = [&](uint32_t mtx, double f) {  // a matrix's x about the screen's middle
        for (int i = 0; i < 3; i++) set(mtx + 4 * i, ldf32(mtx + 4 * i) * f);
        set(mtx + 12, mid + (ldf32(mtx + 12) - mid) * f);
    };
    if (g_screen == kMenu) {
        // a screen whose root is 'n_43' has no stretch to take back: the third-person crosshair (lock_n)
        uint32_t root = parent;
        while (const uint32_t p = parent_of(root)) root = p;
        if (ld32(root + 20) == kN43) return f_02B34334_orig(c);
        if (wide && g_dialogue_glow && ld64(pane + 8) == 0x6D6F79613030ULL) {  // moya00
            // The per-character X already contains the text renderer's
            // aspect adjustment. Cancel the second centering for the anchor
            // while retaining the centered scale of the glow artwork.
            const double x = ldf32(pane + 0xCC);
            const double dx = (x - 304) * (1.0 / k - 1.0);
            set(pane + 0xCC, x + dx);
            set(pane + 0x54, ldf32(pane + 0x54) + dx);
        }
        // The field map's cursor ('f_po_n' in zelda_field_map_point_cursor.blo) and its portals are moved to a place HD reckons
        // with the full stretch: their origin goes where the unsqueezed parent puts it (their shape as any pane's, below).
        auto there = [&] {
            const double p00 = ldf32(parent + 0x78), p03 = ldf32(parent + 0x84);
            set(pane + 0x54, (p00 / k * ldf32(pane + 0x54) + mid + (p03 - mid) / k - p03) / p00);
        };
        if (wide && ld64(pane + 8) == 0x665F706F5F6EULL) there();
        const double moved = g_moved, raised = g_raised;
        const bool free = g_free;
        int full = 0;
        auto fill = [&](bool across = false) {
            squeeze(parent + 0x78, 1 / k), full = 1;
            if (tall < 0.5 || across) return;
            const double f = 1 + 2 * tall / menu_layout::kHigh;
            for (int i = 0; i < 3; i++) set(parent + 0x88 + 4 * i, ldf32(parent + 0x88 + 4 * i) * f);
            set(parent + 0x94, menu_layout::kHigh / 2 + (ldf32(parent + 0x94) - menu_layout::kHigh / 2) * f);
        };
        auto move = [&](double dx) { set(parent + 0x84, ldf32(parent + 0x84) + dx), g_moved += dx; };
        const bool shown = ld8(pane + 0xA8) && kind != 0x50414E, picture = shown && !text;
        if (!parent_of(parent)) squeeze(parent + 0x78, k);  // the root's stretch, for its whole tree
        else if (g_full) {
            if (text && !unstretched(pane)) for (int i = 0; i < 3; i++) set(pane + 0x48 + 4 * i, ldf32(pane + 0x48 + 4 * i) * k);
        } else {
            if (ld32(pane + 20) == kN43)  // its undoing was for the full stretch
                for (int i = 0; i < 3; i++) set(pane + 0x48 + 4 * i, ldf32(pane + 0x48 + 4 * i) / k);
            if (const menu_layout::Rule* r = rule_of(g_rules, pane)) switch (r->mode) {
                case menu_layout::kHide: return;
                case menu_layout::kFill: fill(r->by != 0); break;
                case menu_layout::kFree: g_free = true; break;
                case menu_layout::kThere: there(), g_free = true; break;
                case menu_layout::kArt:
                case menu_layout::kPaper:
                case menu_layout::kParts:
                    if (picture && draw_strips(c, pane, parent, r->mode == menu_layout::kParts ? menu_layout::parts(menu_layout::kPlain[(int)r->by], w)
                                               : menu_layout::strips(r->mode == menu_layout::kArt ? menu_layout::edge(w) : menu_layout::spread(w)), tall)) return;
                    break;
                default: move(menu_layout::shift(*r, w));
            }
            else if (shown && !g_free) {  // a backdrop, or beside the page?
                Drawn g;
                drawn_matrix(pane, parent, g);
                double lo[2] = {1e9, 1e9}, hi[2] = {-1e9, -1e9};
                for (float bx : {ldf32(pane + 0x18), ldf32(pane + 0x20)})
                    for (float by : {ldf32(pane + 0x1C), ldf32(pane + 0x24)})
                        for (int i = 0; i < 2; i++) {
                            const double v = g[i][0] * bx + g[i][1] * by + g[i][3] - (i ? g_raised : g_moved);
                            lo[i] = std::min(lo[i], v), hi[i] = std::max(hi[i], v);
                        }
                const bool high = lo[1] < 2 && hi[1] > menu_layout::kHigh - 2, left = lo[0] < -90, right = hi[0] > 698;
                if (tall >= 0.5 && (hi[1] < 0 || lo[1] > menu_layout::kHigh)) {  // or above or below it, on a taller screen
                    const double dy = (hi[1] < 0 ? -1 : 1) * tall - g_raised;
                    set(parent + 0x94, ldf32(parent + 0x94) + dy), g_raised += dy;
                }
                if (hi[0] < -98.5 || lo[0] > 706.5) move((hi[0] < -98.5 ? -1 : 1) * menu_layout::edge(w) - g_moved);
                else if (text) {}
                else if (left && right && high) fill();
                else if (high && ((left && std::fabs(hi[0] - 304) < 14) || (right && std::fabs(lo[0] - 304) < 14))) {  // half of one
                    if (draw_strips(c, pane, parent, menu_layout::strips(menu_layout::edge(w)), tall)) return;
                }
            }
        }
        g_full += full;
        f_02B34334_orig(c);
        g_full -= full;
        g_moved = moved, g_raised = raised, g_free = free;
        return;
    }
    if (kind == 0x50414E && ld32(pane + 20) != kN43)  // the names beside the buttons ("Roll", ...), a screen of their own (cont_n)
        if (const uint32_t l = ld32(pane + 0xD4); l && ld32(ld32(l) + 4) >> 8 == 0x544258)
            for (uint32_t group = parent; group; group = parent_of(group))
                if (ld32(group + 20) == kN43 && ld64(group + 8) == 0x636F6E745F6EULL && parent_of(group) && !parent_of(parent_of(parent_of(group)))) {
                    const double s = ldf32(parent + 0x78), gx = ldf32(group + 0x84), x16 = hud_layout::at_16x9(gx, w) + ldf32(parent + 0x84) + s * ldf32(pane + 0x54) - gx;
                    double lo = 1e9, hi = -1e9;
                    content_x(pane, x16, lo, hi);
                    if (s > 0) set(pane + 0x54, ldf32(pane + 0x54) + hud_layout::part_shift(gx, lo <= hi ? (lo + hi) / 2 : x16, w) / s);
                    return f_02B34334_orig(c);
                }
    if (ld64(pane + 8) == 0x6D616769635F6EULL && ld64(parent + 8) == 0x6E5F62617365ULL) {  // magic_n in n_base
        const double s = ldf32(parent + 0x78), px = ldf32(parent + 0x84), x = px + s * ldf32(pane + 0x54);
        for (int i = 0; i < 3; i++) set(pane + 0x48 + 4 * i, ldf32(pane + 0x48 + 4 * i) * k);
        if (s > 0) set(pane + 0x54, (hud_layout::middle_bar(x, w) - px) / s);
        return f_02B34334_orig(c);
    }
    const bool label = dpad_group(parent) && ld32(pane + 20) != kN43;  // the D-pad's labels ("Minimap", ...)
    const bool hud_text = text && !dpad_group(parent_of(parent)) && !unstretched(pane);
    const bool group = hud_group(pane);
    const bool glow = ld64(pane + 8) == 0x70696B615F6EULL;  // pika_n: a button's glow, placed by the game (hook_02A95A78)
    if (!hud_text && !label && !group && !glow) return f_02B34334_orig(c);
    const double s = ldf32(parent + 0x78), gx = ldf32(parent + 0x84) + s * ldf32(pane + 0x54);  // its x on screen
    if (group) {
        for (uint32_t l = ld32(pane + 0xD4); l; l = ld32(l + 0xC)) set(ld32(l) + 0x54, ldf32(ld32(l) + 0x54) + hud_part_shift(ld32(l), gx, w));
    } else {
        for (int i = 0; i < 3; i++) set(pane + 0x48 + 4 * i, ldf32(pane + 0x48 + 4 * i) * k);
        if (label)  // its 16:9 offset from the D-pad (juj_i_n, unstretched, in the same group)
            for (uint32_t l = ld32(parent + 0xD4); l; l = ld32(l + 0xC))
                if (ld64(ld32(l) + 8) == 0x6A756A5F695F6EULL) {
                    const double d = ldf32(ld32(l) + 0x54);
                    set(pane + 0x54, d + (ldf32(pane + 0x54) - d) * k);
                }
    }
    f_02B34334_orig(c);
}
}  // namespace

extern "C" void hook_02B34334(Cpu* c) {
    const uint32_t pane = c->r[3], ctx = c->r[4], parent = parent_of(pane);
    if (!parent) button_glyphs::refresh(hostui::res_scale());
    Saved saved;
    interp::blend_pane(pane, saved);  // between the last two steps on hold passes (interp.cpp); a root's alpha fades whole screens
    if (!parent) {  // a screen's root
        if (ld32(ctx + 0xB8) != 0x100AA998) f_02B34334_orig(c);  // not a J2DOrthoGraph
        else {
            const int outer = g_screen, full = g_full;
            const auto rules = g_rules;
            const double moved = g_moved, raised = g_raised;
            drawn_as(pane, g_screen = screen_of(c->r[1]));
            g_rules = g_screen == kMenu ? rules_of(pane) : nullptr;
            g_full = 0, g_moved = g_raised = 0;  // g_free: a root has no pane above it
            if (g_screen == kHud) find_places();
            f_02B34334_orig(c);
            g_screen = outer, g_rules = rules, g_full = full, g_moved = moved, g_raised = raised;
        }
    } else {
        if (g_screen == kHud)
            if (const int a = button_of(pane); a >= 0) {
                hud_buttons::Point d = hud_buttons::shift(g_places, hud_buttons::Action(a));
                static const uint64_t names[] = {name_key("abtn_n", 6), name_key("bbtn_n", 6)};
                if (g_own_buttons && a <= hud_buttons::kB && ld64(pane + 8) == names[a])
                    if (const int n = label_letters(pane)) d.x += hud_buttons::label_shift(g_places, hud_buttons::Action(a), n);
                const double sx = ldf32(parent + 0x78), sy = ldf32(parent + 0x8C);
                if ((d.x || d.y) && sx > 0 && sy > 0) {
                    saved.push_back({pane + 0x54, ld32(pane + 0x54)}), saved.push_back({pane + 0x64, ld32(pane + 0x64)});
                    stf32(pane + 0x54, ldf32(pane + 0x54) + d.x / sx), stf32(pane + 0x64, ldf32(pane + 0x64) + d.y / sy);
                }
            }
        draw_wide(c, pane, ctx, parent, saved);
    }
    if (ui_dump::on()) ui_dump::pane(pane, ctx, c->r[1], g_screen == kHud ? "hud" : g_screen == kGamePad ? "pad" : "menu");
    for (auto it = saved.rbegin(); it != saved.rend(); ++it) st32(it->first, it->second);
}

constexpr uint32_t kLeft = 0x1012B398, kTop = 0x1012B39C, kWidth = 0x1012B3A8, kHeight = 0x1012B3AC;  // the 2D screen (setTvSize)
extern "C" void f_02A95A78_orig(Cpu* c);
extern "C" void hook_02A95A78(Cpu* c) {  // CPaneMgr::getGlobalVtx(Vec* out, CPaneMgr*, J2DPane*, Mtx*, u8 corner, ...)
    const uint32_t out = c->r[3], sp = c->r[1], pane = c->r[5], mtx = c->r[6], lr = (uint32_t)c->lr;
    const double w = ld16(aspect::kTvSize + 4);
    // getGlobalVtxCenter reads two corners for its caller
    const uint32_t caller = lr == 0x02A95E3C || lr == 0x02A95E5C ? ld32(ld32(sp) + 4) : lr;
    // drawPikari's caller (02A31098) asks for a HUD button's center and draws its glow there, in a screen of its own; an item
    // just chosen flies to its button (02A36604). The game's answer is where the button is before it is moved.
    if (caller == 0x02A310F8 || caller == 0x02A37190) {
        f_02A95A78_orig(c);
        const hud_buttons::Point d = button_moved(pane);
        stf32(out, ldf32(out) + d.x + (w > aspect::kWideW ? hud_button_shift(pane, w) : 0));
        stf32(out + 4, ldf32(out + 4) + d.y);
        return;
    }
    if (lr == 0x02A95BA8 || w <= aspect::kWideW) {  // for its parent, or not a wide screen
        const double high = ldf32(kHeight) / menu_layout::kHigh, top = ldf32(kTop);
        f_02A95A78_orig(c);
        // The dungeon map's clip is made from its frame's upper left and lower right corners, kept side by side: y / high / high,
        // and the height as it is. That is right at 16:9 only, so on a taller screen it gets the y that comes out right.
        const bool first = lr == 0x029BF514 || lr == 0x029BF9F0 || lr == 0x029BFBE8, second = lr == 0x029BF534 || lr == 0x029BFA10 || lr == 0x029BFC08;
        if (high > 1.001 && (lr == 0x029DF48C || lr == 0x029DF4B4)) stf32(out + 4, ldf32(out + 4) - top);  // the field map's leaves out the screen's top
        if (high > 1.001 && first) stf32(out + 4, (ldf32(out + 4) - top) * high);
        if (high > 1.001 && second) {
            const double y = ldf32(out - 8);  // the first corner's, already changed
            stf32(out + 4, y + (ldf32(out + 4) - (y / high + top)) / high);
        }
        return;
    }
    uint32_t root = pane;
    while (const uint32_t p = parent_of(root)) root = p;
    const bool menu = drawn_on(root, caller < 0x02A2C000 || caller >= 0x02A40000 ? kMenu : kHud) == kMenu;  // not drawn yet: not the meter's
    if (!menu || ld32(root + 20) == kN43 || screen_of(sp) == kGamePad) return f_02A95A78_orig(c);
    // what it is at 16:9 (the screen's left edge and width: setTvSize), and how far the draw moves it
    const uint32_t left = ld32(kLeft), width = ld32(kWidth);
    stf32(kLeft, menu_layout::kPageL), stf32(kWidth, aspect::kWideW);
    f_02A95A78_orig(c);
    st32(kLeft, left), st32(kWidth, width);
    double moved = 0;
    if (const auto* rules = rules_of(root))
        for (uint32_t p = pane; p; p = parent_of(p))
            if (const menu_layout::Rule* r = rule_of(rules, p)) moved += menu_layout::shift(*r, w);
    // what the game does with it is drawn in a menu's screen, which narrows it onto the page, or straight on the screen
    const double f = screen_coordinates(caller) ? 1 : w / aspect::kWideW;
    stf32(out, 304 + (ldf32(out) + moved - 304) * f);
    if (mtx) {
        for (int i = 0; i < 3; i++) stf32(mtx + 4 * i, ldf32(mtx + 4 * i) * f);
        stf32(mtx + 12, 304 + (ldf32(mtx + 12) + moved - 304) * f);
    }
}

// The field map's width on screen (dMenu_Fmap2DBack_c): its layout width x 1012B378. setTvSize makes that number the screen's
// shape over 608:448, which is the 2D layer's stretch as long as the screen is 448 high. On a taller one (16:10) it came out
// 448 / height too narrow, and the rivers and roads ended a tenth of the map before its right edge.
extern "C" void f_029DB358_orig(Cpu* c);
extern "C" void hook_029DB358(Cpu* c) {
    f_029DB358_orig(c);
    const double high = ldf32(kHeight);
    if (high > menu_layout::kHigh + 0.5) c->f[1].ps0 = c->f[1].ps1 = (float)menu_layout::map_width(c->f[1].ps0, high);
}

// The selection brackets' setPos(cursor, pane, x, y, scaled): from the screen to the 608-unit layout, as wide as the pane; a
// 'n_43' pane's width has the stretch taken back. It is the page's stretch they are drawn with.
extern "C" void f_02AAD0EC_orig(Cpu* c);
extern "C" void hook_02AAD0EC(Cpu* c) {
    const double w = ld16(aspect::kTvSize + 4);
    uint32_t root = c->r[4];
    while (const uint32_t p = parent_of(root)) root = p;
    if (w <= aspect::kWideW || drawn_on(root, kMenu) == kGamePad || screen_of(c->r[1]) == kGamePad) return f_02AAD0EC_orig(c);
    const uint32_t left = ld32(kLeft), width = ld32(kWidth);
    stf32(kLeft, menu_layout::kPageL), stf32(kWidth, aspect::kWideW);
    c->f[1].ps0 = c->f[1].ps1 = 304 + (c->f[1].ps0 - 304) * aspect::kWideW / w;
    f_02AAD0EC_orig(c);
    st32(kLeft, left), st32(kWidth, width);
}

// J2DPane::getGlbVtx(Vec* out, J2DPane*, u8 corner): a corner as it was last drawn, so on the page. The item screen puts its
// brackets (02B01150) and the lantern's gauge (02B00EE0, for the lantern only: item 72) by the middle of an item's corners, in
// screens of their own that are narrowed again. Its counts are drawn straight at such places.
// The dungeon map draws its rooms at such a corner (029BFA70), but asks before the frame is drawn: its place is still in the
// screen's full stretch, which the tree's top pane tells.
extern "C" void f_02B34120_orig(Cpu* c);
extern "C" void hook_02B34120(Cpu* c) {
    const uint32_t out = c->r[3], pane = c->r[4], lr = (uint32_t)c->lr;
    const double w = ld16(aspect::kTvSize + 4);
    const bool narrowed = lr == 0x02B014E0 || lr == 0x02B014F8 || (lr >= 0x02B00F6C && lr <= 0x02B00FA8 && c->r[24] == 72);
    f_02B34120_orig(c);
    const double x = (ldf32(pane + 0x18) + ldf32(pane + 0x20)) / 2, y = (ldf32(pane + 0x1C) + ldf32(pane + 0x24)) / 2;
    const double middle = ldf32(pane + 0x78) * x + ldf32(pane + 0x7C) * y + ldf32(pane + 0x84);
    if (lr >= 0x02A3621C && lr < 0x02A36604 && c->r[27] < 4) {  // the HUD's gauge for the lantern in slot r27 (hud_layout.h)
        const double moved = button_moved(pane).x + (w > aspect::kWideW ? hud_layout::anchor(500, w) : 0);  // the buttons are at the right
        const double offset = ldf32(0x10099DE8) + ldf32(0x10099DEC + 4 * c->r[27]);
        stf32(out, ldf32(out) + hud_layout::gauge_middle(middle, moved, offset, std::max<double>(w, aspect::kWideW)) - middle);
        return;
    }
    if (w <= aspect::kWideW) return;
    if (lr == 0x029BFA74) {
        uint32_t top = pane;
        while (parent_of(top) && parent_of(parent_of(top))) top = parent_of(top);
        if (const double scale = ldf32(top + 0x78); scale > 0) stf32(out, 304 + (ldf32(out) - 304) * (aspect::kWideW / 608.0) / scale);
        return;
    }
    if (!narrowed) return;
    stf32(out, ldf32(out) + (middle - 304) * (w / aspect::kWideW - 1));
}

// The HUD's item counts (the arrows beside the bow, ...): dMeter2Draw_c::draw draws each digit with J2DPicture::draw(x,
// y, w, h) (02B38B94, from 02A31300..02A314B4) at its item's place as 16:9 had it (the item's pane manager keeps it),
// while the item itself keeps its 16:9 distance from the screen's edge (draw_wide): the digits go with it.
extern "C" void f_02B38B94_orig(Cpu* c);
extern "C" void hook_02B38B94(Cpu* c) {
    const double extra = (ld16(aspect::kTvSize + 4) - aspect::kWideW) / 2.0;
    if (c->lr >= 0x02A31300 && c->lr < 0x02A314B4) {
        if (extra > 0.5) {
            const double x16 = 304 + (c->f[1].ps0 - 304) * 608 / aspect::kWideW;  // in the layout's units
            c->f[1].ps0 += x16 > 438.67 ? extra : x16 < 169.33 ? -extra : 0;  // the right or left third, as draw_wide's anchor
        }
        // the item's pane manager, as the caller finds it: r23 is the slot, r27 the meter
        const uint32_t slot = c->r[23], item = slot < 4 ? ld32(slot == 3 ? c->r[27] + 0x39C : c->r[27] + 0x3A0 + 4 * slot) : 0;
        const hud_buttons::Point d = item ? button_moved(ld32(item)) : hud_buttons::Point{0, 0};
        c->f[1].ps0 += d.x, c->f[2].ps0 += d.y;
    }
    f_02B38B94_orig(c);
}

// J2DPane's cull test for a picture drawn at a place (02B3420C, from J2DPicture::draw(x, y, w, h); the TV minimap):
// HD drops one that ends left of x -100 or starts right of 708, 16:9's screen in the layout's units (100AAA5C,
// 100AAA60, which other code shares). Wider screens reach further: the test gets the screen's edges.
extern "C" void f_02B3420C_orig(Cpu* c);
extern "C" void hook_02B3420C(Cpu* c) {
    const double half = ld16(aspect::kTvSize + 4) / 2.0;
    const uint32_t lo = ld32(0x100AAA5C), hi = ld32(0x100AAA60);
    stf32(0x100AAA5C, 304 - half);
    stf32(0x100AAA60, 304 + half);
    f_02B3420C_orig(c);
    st32(0x100AAA5C, lo);
    st32(0x100AAA60, hi);
}
