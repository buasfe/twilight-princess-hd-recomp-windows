// The game keeps its speed when pictures cannot be drawn in time (runtime/src/pass_clock.h).
#include "../src/pass_clock.h"

#include <cmath>
#include <cstdio>

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); g_failed++; } } while (0)

constexpr double kStep = 2 * 0.016683333;
struct Run { double speed; double pictures; unsigned long long left_out; bool records = true; };

// passes that take `cost` seconds each; a picture is never shown before its slot, as the flips' own clock has it
static Run play(int passes, double cost, double seconds, bool keep_time = true) {
    interp::PassClock clock;
    double now = 5, shown = 5;
    int phase = 0, steps = 0, pictures = 0, last = passes;
    Run r{};
    while (now < 5 + seconds) {
        const int next = keep_time ? clock.next(now, phase, passes, kStep) : phase < passes ? phase + 1 : 0;
        if (next == 0) steps++, r.records = r.records && (steps < 3 || last == passes);
        phase = last = next;
        now += cost;
        shown = std::fmax(shown + kStep / (passes + 1), now);
        now = std::fmax(now, shown - kStep / (passes + 1));
        pictures++;
    }
    r.speed = steps * kStep / seconds, r.pictures = pictures / seconds, r.left_out = clock.left_out;
    return r;
}

int main() {
    // in time: every picture, the game's own speed
    for (int n : {0, 1, 3, 7}) {
        const Run r = play(n, 0.3 * kStep / (n + 1), 60);
        CHECK(std::fabs(r.speed - 1) < 0.005 && r.left_out == 0 && r.records);
    }
    // 120 fps where a picture takes 11.3 or 16 ms, as measured: before, 74% and 52% of the speed; now all of it
    for (double cost : {0.0113, 0.016}) {
        CHECK(play(3, cost, 60, false).speed < 0.8);
        const Run r = play(3, cost, 60);
        CHECK(std::fabs(r.speed - 1) < 0.01 && r.left_out > 0 && r.records);
        CHECK(r.pictures > 0.95 / cost);  // and as many pictures as can be drawn
    }
    CHECK(std::fabs(play(7, 0.0113, 60).speed - 1) < 0.01);
    // also where not even two pictures a step can be drawn, down to the 30 a second the game itself needs
    for (int n : {1, 3, 7}) CHECK(std::fabs(play(n, 0.019, 60).speed - 1) < 0.01 && std::fabs(play(n, 0.031, 60).speed - 1) < 0.02);
    // never faster than real time, also after an overload
    interp::PassClock c;
    double now = 0;
    int phase = 0, steps = 0;
    for (int i = 0; i < 40000; i++) {
        phase = c.next(now, phase, 3, kStep);
        steps += phase == 0;
        now += i < 4000 ? 0.014 : kStep / 4;
    }
    CHECK(steps * kStep < now * 1.002 && steps * kStep > now * 0.99);
    // a loading pause is not caught up
    c = {};
    c.next(0, 3, 3, kStep), c.next(0.001, 0, 3, kStep);
    const auto before = c.left_out;
    c.next(2.0, 1, 3, kStep);
    CHECK(c.left_out == before);
    if (!g_failed) std::printf("pass clock: all checks passed\n");
    return g_failed != 0;
}
