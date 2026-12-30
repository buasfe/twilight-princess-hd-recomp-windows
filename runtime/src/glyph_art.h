// Button pictures drawn from shapes (original artwork, no font and no console maker's files): dark, glossy buttons with the
// usual colours of each family's face buttons, sharp at any size. RGBA8, straight alpha.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

namespace glyph_art {
struct Rgb { float r, g, b; };
enum class Shape { Round, Bumper, Trigger, Key };
enum class Mark { Text, Cross, Circle, Square, Triangle, Menu, View, Up, Down, Left, Right, None };
struct Look {
    Shape shape = Shape::Round;
    Mark mark = Mark::Text;
    std::string_view text;       // letters of kStrokes only (drawable())
    Rgb ink{0.95f, 0.96f, 0.97f};
    bool light = false;          // Nintendo's: a light button, a dark letter
    bool dimmed = false;         // cannot be used now
};
// face buttons: south, east, west, north
constexpr Rgb kXbox[4] = {{0.42f, 0.83f, 0.27f}, {0.96f, 0.30f, 0.27f}, {0.30f, 0.62f, 1.00f}, {1.00f, 0.80f, 0.16f}};
constexpr Rgb kPlayStation[4] = {{0.45f, 0.66f, 0.98f}, {0.97f, 0.36f, 0.38f}, {0.95f, 0.53f, 0.78f}, {0.27f, 0.83f, 0.69f}};

inline float seg(float x, float y, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay, t = std::clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.f, 1.f);
    return std::hypot(x - ax - t * dx, y - ay - t * dy);
}
// an arc from angle a over `sweep` (degrees, clockwise from the right as y points down)
inline float arc(float x, float y, float cx, float cy, float r, float a, float sweep) {
    constexpr float k = 3.14159265f / 180;
    float g = std::atan2(y - cy, x - cx) / k - a;
    g -= 360 * std::floor(g / 360);
    if (g <= sweep) return std::fabs(std::hypot(x - cx, y - cy) - r);
    const float e = (a + sweep) * k, s = a * k;
    return std::min(std::hypot(x - cx - r * std::cos(s), y - cy - r * std::sin(s)), std::hypot(x - cx - r * std::cos(e), y - cy - r * std::sin(e)));
}
// a letter's strokes in a box one unit high; the distance to them, and the letter's width
inline float letter(char c, float x, float y, float& w) {
    auto S = [&](float a, float b, float d, float e) { return seg(x, y, a, b, d, e); };
    auto A = [&](float cx, float cy, float r, float a, float s) { return arc(x, y, cx, cy, r, a, s); };
    switch (c) {
    case 'A': w = .84f; return std::min({S(0, 1, .42f, 0), S(.42f, 0, .84f, 1), S(.15f, .66f, .69f, .66f)});
    case 'B': w = .66f; return std::min({S(0, 0, 0, 1), S(0, 0, .36f, 0), A(.36f, .24f, .24f, -90, 180), S(0, .48f, .4f, .48f), A(.4f, .74f, .26f, -90, 180), S(0, 1, .4f, 1)});
    case 'E': w = .6f; return std::min({S(0, 0, 0, 1), S(0, 0, .6f, 0), S(0, .49f, .54f, .49f), S(0, 1, .6f, 1)});
    case 'H': w = .7f; return std::min({S(0, 0, 0, 1), S(.7f, 0, .7f, 1), S(0, .49f, .7f, .49f)});
    case 'L': w = .56f; return std::min(S(0, 0, 0, 1), S(0, 1, .56f, 1));
    case 'M': w = .86f; return std::min({S(0, 1, 0, 0), S(0, 0, .43f, .62f), S(.43f, .62f, .86f, 0), S(.86f, 0, .86f, 1)});
    case 'N': w = .72f; return std::min({S(0, 1, 0, 0), S(0, 0, .72f, 1), S(.72f, 1, .72f, 0)});
    case 'R': w = .66f; return std::min({S(0, 0, 0, 1), S(0, 0, .37f, 0), A(.37f, .26f, .26f, -90, 180), S(0, .52f, .37f, .52f), S(.33f, .52f, .66f, 1)});
    case 'S': w = .62f; return std::min({A(.31f, .26f, .26f, 90, 235), A(.31f, .75f, .25f, -90, 235), S(.29f, .52f, .33f, .5f)});
    case 'T': w = .74f; return std::min(S(0, 0, .74f, 0), S(.37f, 0, .37f, 1));
    case 'X': w = .78f; return std::min(S(0, 0, .78f, 1), S(.78f, 0, 0, 1));
    case 'Y': w = .8f; return std::min({S(0, 0, .4f, .5f), S(.8f, 0, .4f, .5f), S(.4f, .5f, .4f, 1)});
    case 'Z': w = .68f; return std::min({S(0, 0, .68f, 0), S(.68f, 0, 0, 1), S(0, 1, .68f, 1)});
    case '1': w = .28f; return std::min(S(0, .2f, .28f, 0), S(.28f, 0, .28f, 1));
    case '2': w = .62f; return std::min({A(.3f, .29f, .29f, 180, 215), S(.538f, .456f, 0, 1), S(0, 1, .62f, 1)});
    case '3': w = .6f; return std::min({A(.3f, .25f, .25f, 200, 250), A(.3f, .74f, .26f, -90, 250)});
    case '+': w = .8f; return std::min(S(0, .5f, .8f, .5f), S(.4f, .1f, .4f, .9f));
    case '-': w = .7f; return S(0, .5f, .7f, .5f);
    default: w = -1; return 1e9f;
    }
}
inline bool drawable(std::string_view text) {
    if (text.empty() || text.size() > 3) return false;
    for (char c : text) {
        float w;
        letter(c, 0, 0, w);
        if (w < 0) return false;
    }
    return true;
}
inline float mark_distance(Mark m, float x, float y, float s) {  // around the middle; s: half its size
    switch (m) {
    case Mark::Cross: return std::min(seg(x, y, -s, -s, s, s), seg(x, y, -s, s, s, -s));
    case Mark::Circle: return std::fabs(std::hypot(x, y) - s * 1.08f);
    case Mark::Square: return std::min({seg(x, y, -s, -s, s, -s), seg(x, y, s, -s, s, s), seg(x, y, s, s, -s, s), seg(x, y, -s, s, -s, -s)});
    case Mark::Menu: return std::min({seg(x, y, -s, -s * .7f, s, -s * .7f), seg(x, y, -s, 0, s, 0), seg(x, y, -s, s * .7f, s, s * .7f)});
    case Mark::View: {  // two windows, one before the other
        auto box = [&](float l, float t, float r, float b) { return std::min({seg(x, y, l, t, r, t), seg(x, y, r, t, r, b), seg(x, y, r, b, l, b), seg(x, y, l, b, l, t)}); };
        return std::min({box(-s, -s * .8f, s * .3f, s * .3f), seg(x, y, s * .8f, -s * .3f, s, -s * .3f), seg(x, y, s, -s * .3f, s, s * .8f), seg(x, y, s, s * .8f, -s * .3f, s * .8f)});
    }
    case Mark::Up: return std::min({seg(x, y, 0, -s, 0, s), seg(x, y, 0, -s, -s * .7f, -s * .25f), seg(x, y, 0, -s, s * .7f, -s * .25f)});
    case Mark::Down: return mark_distance(Mark::Up, x, -y, s);
    case Mark::Left: return mark_distance(Mark::Up, y, x, s);
    case Mark::Right: return mark_distance(Mark::Up, y, -x, s);
    case Mark::None: return 1e9f;
    default: return std::min({seg(x, y, 0, -s * 1.08f, s * 1.12f, s * .86f), seg(x, y, s * 1.12f, s * .86f, -s * 1.12f, s * .86f), seg(x, y, -s * 1.12f, s * .86f, 0, -s * 1.08f)});
    }
}
// the button's outline: the distance outside (> 0) or inside, for a button hx by hy half as large around the middle
inline float outline(Shape shape, float x, float y, float hx, float hy) {
    if (shape == Shape::Round) return std::hypot(x, y) - std::min(hx, hy);
    float top = hy * .55f, bottom = hy * .55f;  // corners
    if (shape == Shape::Bumper) top = hy * .85f, bottom = hy * .4f;
    if (shape == Shape::Trigger) top = std::min(hx, hy) * .8f, bottom = std::min(hx, hy) * .3f;
    if (shape == Shape::Key) top = bottom = std::min(hx, hy) * .3f;
    const float r = y < 0 ? top : bottom, qx = std::fabs(x) - hx + r, qy = std::fabs(y) - hy + r;
    return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
}
// The picture, w by h, of a button fill_x by fill_y as large around the middle; plate: with the button, or its mark alone.
inline std::vector<uint8_t> draw(const Look& k, int w, int h, float fill_x, float fill_y, bool plate) {
    if (w < 1 || h < 1 || w > 2048 || h > 2048 || (k.mark == Mark::Text && !drawable(k.text))) return {};
    std::vector<uint8_t> out(size_t(w) * h * 4);
    const float hx = w * fill_x / 2 - .5f, hy = h * fill_y / 2 - .5f, half = std::min(hx, hy);
    // the mark's size: as high as fits, and no wider than the button's straight part
    float width = 0;
    constexpr float gap = .24f;
    if (k.mark == Mark::Text) {
        for (char c : k.text) {
            float lw;
            letter(c, 0, 0, lw);
            width += lw + (width > 0 ? gap : 0);
        }
    }
    const float space = plate ? (k.shape == Shape::Round ? 1.0f : 1.35f) : 1.7f;
    float high = k.shape == Shape::Bumper && plate ? hy * 1.02f : half * space;  // letters' height
    if (width > 0) high = std::min(high, hx * (plate ? (k.text.size() == 1 ? 1.25f : k.shape == Shape::Round ? 1.12f : 1.2f) : 1.7f) / width);
    const float s = half * (plate ? .44f : .72f), line = k.mark == Mark::Text ? high * .185f : half * (plate ? .155f : .24f);
    const float ring = std::max(half * .075f, .8f);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            const float x = i + .5f - w * .5f, y = j + .5f - h * .5f;
            float d = 1e9f;
            if (k.mark == Mark::Text) {
                float at = -width / 2;
                for (char c : k.text) {
                    float lw;
                    d = std::min(d, letter(c, x / high - at, y / high + .5f, lw) * high);
                    at += lw + gap;
                }
            } else {
                d = mark_distance(k.mark, x, y + (k.mark == Mark::Triangle ? half * .05f : 0), s);
            }
            const float ink = std::clamp(line * .5f - d + .5f, 0.f, 1.f);
            Rgb c = k.light && plate ? Rgb{.13f, .14f, .16f} : k.ink;
            float alpha = ink;
            if (plate) {
                const float o = outline(k.shape, x, y, hx, hy), a = std::clamp(.5f - o, 0.f, 1.f);
                const float up = std::clamp(.5f - y / (2 * hy), 0.f, 1.f);  // lit from above
                const float body = k.light ? .74f + .2f * up : .085f + .115f * up * up;
                const float edge = std::clamp(o + ring + .5f, 0.f, 1.f), rim = k.light ? .45f : .50f + .28f * up;
                const float base = body + (rim - body) * edge;
                Rgb b{base, base * (k.light ? 1 : 1.02f), base * (k.light ? .99f : 1.08f)};
                c = {b.r + (c.r - b.r) * ink, b.g + (c.g - b.g) * ink, b.b + (c.b - b.b) * ink};
                alpha = a;
            }
            const float shade = k.dimmed ? .55f : 1;
            uint8_t* p = &out[(size_t(j) * w + i) * 4];
            const float v[4] = {c.r * shade, c.g * shade, c.b * shade, alpha};
            for (int n = 0; n < 4; n++) p[n] = uint8_t(std::lround(std::clamp(v[n], 0.f, 1.f) * 255));
        }
    return out;
}
}  // namespace glyph_art
