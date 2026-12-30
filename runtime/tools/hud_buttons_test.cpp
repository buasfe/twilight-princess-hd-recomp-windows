// The HUD's buttons where the controller has them (runtime/src/hud_buttons.h) and their pictures (runtime/src/glyph_art.h).
#include "../src/glyph_art.h"
#include "../src/hud_buttons.h"

#include <cstdio>
#include <cstring>

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); g_failed++; } } while (0)
using namespace hud_buttons;

int main(int argc, char** argv) {
    // the Wii U's own arrangement stays where it is
    for (Action a : {kA, kB, kX, kY}) CHECK(shift(places({kEast, kSouth, kNorth, kWest}), a).x == 0 && shift(places({kEast, kSouth, kNorth, kWest}), a).y == 0);
    // an Xbox controller bound by its letters: A below, B on the right, X on the left, Y above
    const Places xbox = places({kSouth, kEast, kWest, kNorth});
    CHECK(xbox[kA] == kSouth && xbox[kB] == kEast && xbox[kX] == kWest && xbox[kY] == kNorth);
    CHECK(shift(xbox, kA).x == -23 && shift(xbox, kA).y == 23 && shift(xbox, kB).x == 23 && shift(xbox, kX).y == 22);
    // every set of bindings: four different places, and a button bound to one of the four alone is at it
    for (int i = 0; i < 625; i++) {
        const Places of = {Place(i % 5), Place(i / 5 % 5), Place(i / 25 % 5), Place(i / 125)};
        const Places at = places(of);
        int seen = 0;
        for (int a = 0; a < 4; a++) {
            CHECK(at[a] != kElsewhere);
            seen |= 1 << at[a];
            int same = 0;
            for (int b = 0; b < 4; b++) same += of[b] == of[a];
            if (of[a] != kElsewhere && same == 1) CHECK(at[a] == of[a]);
        }
        CHECK(seen == 15);
    }
    // the pictures: each family's colours, opaque in the middle, clear outside, and the same at every size
    using namespace glyph_art;
    const char* letters[] = {"A", "B", "X", "Y"};
    for (int size : {24, 72, 216})
        for (int i = 0; i < 8; i++) {
            const Look look{Shape::Round, i < 4 ? Mark::Text : Mark(1 + (i - 4)), i < 4 ? letters[i] : "", i < 4 ? kXbox[i] : kPlayStation[i - 4]};
            const auto p = draw(look, size, size, .9f, .9f, true);
            CHECK(p.size() == size_t(size) * size * 4);
            CHECK(p[3] == 0 && p[(size_t(size / 2) * size + size / 2) * 4 + 3] == 255);
            float best[3] = {}, most = 0;  // the most colourful pixel is the family's colour
            for (size_t k = 0; k < p.size(); k += 4)
                if (const float c = float(std::max({p[k], p[k + 1], p[k + 2]}) - std::min({p[k], p[k + 1], p[k + 2]})); c > most && p[k + 3] == 255)
                    most = c, best[0] = p[k] / 255.f, best[1] = p[k + 1] / 255.f, best[2] = p[k + 2] / 255.f;
            CHECK(std::fabs(best[0] - look.ink.r) < .06f && std::fabs(best[1] - look.ink.g) < .06f && std::fabs(best[2] - look.ink.b) < .06f);
        }
    for (const char* t : {"LB", "RB", "LT", "RT", "L1", "R1", "L2", "R2", "L3", "R3", "ZL", "ZR", "L", "R", "LS", "RS", "+", "-"}) CHECK(drawable(t));
    CHECK(!drawable("Enter") && !drawable("") && draw({Shape::Round, Mark::Text, "?"}, 32, 32, 1, 1, true).empty());
    if (argc > 1) {  // a sheet to look at: raw RGBA, 1200 x 480
        std::vector<uint8_t> sheet(1200 * 480 * 4, 90);
        auto put = [&](int col, int row, const Look& l, float fy) {
            const auto p = draw(l, 110, 110, .9f, fy, true);
            for (int y = 0; y < 110 && !p.empty(); y++)
                for (int x = 0; x < 110; x++) {
                    uint8_t* q = &sheet[((row * 118 + 5 + y) * 1200 + col * 118 + 5 + x) * 4];
                    const uint8_t* s = &p[(y * 110 + x) * 4];
                    for (int n = 0; n < 3; n++) q[n] = uint8_t((s[n] * s[3] + q[n] * (255 - s[3])) / 255);
                    q[3] = 255;
                }
        };
        for (int i = 0; i < 4; i++) put(i, 0, {Shape::Round, Mark::Text, letters[i], kXbox[i]}, .9f), put(i + 5, 0, {Shape::Round, Mark(1 + i), "", kPlayStation[i]}, .9f);
        const char* b[] = {"LB", "RB", "LT", "RT", "L1", "R1", "L2", "R2", "ZL", "ZR"};
        for (int i = 0; i < 10; i++) put(i, 1, {i % 4 < 2 && i < 8 ? Shape::Bumper : Shape::Trigger, Mark::Text, b[i]}, i % 4 < 2 && i < 8 ? .52f : .8f);
        for (int i = 0; i < 4; i++) put(i, 2, {Shape::Round, Mark::Text, letters[i], {}, true}, .9f), put(i + 5, 2, {Shape::Round, Mark::Text, letters[i], kXbox[i], false, true}, .9f);
        const char* o[] = {"LS", "RS", "L3", "R3", "+", "-", "E", "H", "M", "N"};
        for (int i = 0; i < 10; i++) put(i, 3, {i < 6 ? Shape::Round : Shape::Key, Mark::Text, o[i]}, .9f);
        if (std::FILE* f = std::fopen(argv[1], "wb")) std::fwrite(sheet.data(), 1, sheet.size(), f), std::fclose(f);
    }
    {   // THE FAULT: "Confirm" beside A covered the A. A name starts at the button's edge or beyond it, and ends on the screen.
        using namespace hud_buttons;
        for (const Places& at : {places({kEast, kSouth, kNorth, kWest}), places({kSouth, kEast, kWest, kNorth}), places({kWest, kNorth, kSouth, kEast})})
            for (Action act : {kA, kB})
                for (int n = 1; n <= 16; n++) {
                    const double starts = kAt[at[act]].x + (act == kA ? 4.4 : 6.4), d = label_shift(at, act, n);
                    CHECK(d >= 0 && (d == 0 || starts + d + n * 5.9 <= 706.01));
                    if (n <= 7) CHECK(starts + d >= kAt[at[act]].x + 13.5);
                }
        CHECK(label_shift(places({kEast, kSouth, kNorth, kWest}), kX, 5) == 0 && label_shift(places({kEast, kSouth, kNorth, kWest}), kA, 12) == 0);
    }
    if (!g_failed) std::printf("hud buttons: all checks passed\n");
    return g_failed != 0;
}
