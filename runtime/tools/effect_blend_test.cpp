// Effects between two logic steps (runtime/src/effect_blend.h): particles, weather elements, and counters advanced by draws.
#include "../src/effect_blend.h"

#include <cstdio>

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); g_failed++; } } while (0)
using namespace interp;

int main() {
    // angles take the short way round, also past half a turn
    CHECK(mix_angle(0, 1000, 0.5f) == 500 && mix_angle(32000, -32000, 0.5f) == int16_t(32768) && mix_angle(-100, 100, 0.25f) == -50);
    CHECK(mix_alpha(0, 255, 1) == 255 && mix_alpha(255, 0, 1) == 0 && mix_alpha(10, 20, 0.5f) == 15);
    CHECK(mixable(0, 299) && !mixable(0, 301) && !mixable(NAN, 1) && !mixable(1, INFINITY));
    // the lantern's halo: one particle of one step every step is the same halo; a puff's particles are not
    CHECK(OneStep::is(0, 1) && !OneStep::is(0, 17) && !OneStep::is(1, 1));
    CHECK(OneStep::same(1, 1) && !OneStep::same(1, 2) && !OneStep::same(0, 0));
    // a counter that each draw advances: the same speed at every rate, evenly, also where it goes round
    for (int passes : {0, 1, 3, 7}) {
        const float rate = 4, turn = 360;
        auto draw = [&](float& v) { v += rate; if (v >= turn) v -= turn; return v; };
        float v = 0, shown = 0;
        DrawCounter c;
        for (int step = 0; step < 300; step++) {
            for (int phase = 0; phase <= passes; phase++) {
                const float was = v;
                float now;
                if (phase == 0) now = draw(v), c.logic(was, v);
                else { float copy = c.hold(v, phase, passes); now = draw(copy); }  // and v stays
                if (step) CHECK(std::fabs(std::fmod(now - shown + turn, turn) - rate / (passes + 1)) < 0.01f);
                shown = now;
            }
            CHECK(std::fabs(v - std::fmod(rate * (step + 1), turn)) < 0.01f);  // as at 30 fps
        }
    }
    // changed by the game in between: drawn as it is
    DrawCounter c;
    c.logic(1, 2);
    CHECK(c.hold(50, 1, 3) == 50);
    if (!g_failed) std::printf("effect blend: all checks passed\n");
    return g_failed != 0;
}
