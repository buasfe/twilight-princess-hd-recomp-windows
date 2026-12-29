// The button highlight at 30, 60, 120 and 240 fps: the same length, never past its end, never back to its first frame
// (the published build ended it early and then showed the first, brightest frame once).
#include "../src/held_animation.h"

#include <cmath>
#include <cstdio>
#include <vector>

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); g_failed++; } } while (0)

// the game's rule: a draw adds the rate, and past the end stops at 0. Returns the frame it shows
static float draw(float& stored, float rate, float end) {
    stored = stored + rate <= end ? stored + rate : 0.0f;
    return stored;
}

// every picture's frame, from the button's change until the game stops drawing the highlight (it draws while frame > 0)
static std::vector<float> play(int passes, bool fixed, float rate, float end) {
    std::vector<float> shown;
    float stored = 1.0f;
    for (int step = 0; step < 1000 && stored > 0; step++)
        for (int pass = 0; pass <= passes && stored > 0; pass++) {
            if (pass == 0 || !fixed) { shown.push_back(draw(stored, rate, end)); continue; }
            float copy = stored;
            shown.push_back(draw(copy, interp::held_advance(stored, rate, end, pass, passes), end));
        }
    return shown;
}

int main() {
    for (const float rate : {1.0f, 1.5f, 2.0f, 0.7f})
        for (const float end : {19.0f, 24.0f, 30.0f}) {
            const size_t steps = play(0, true, rate, end).size();
            for (const int passes : {1, 3, 7}) {
                const std::vector<float> shown = play(passes, true, rate, end);
                // the step that ends the highlight draws once more and then no hold passes
                CHECK(shown.size() == (steps - 1) * size_t(passes + 1) + 1);
                for (size_t i = 1; i + 1 < shown.size(); i++) CHECK(shown[i] >= shown[i - 1] && shown[i] <= end);
                // each logic pass shows what the game shows at 30 fps
                const std::vector<float> original = play(0, true, rate, end);
                for (size_t i = 0; i < steps; i++) CHECK(std::fabs(shown[i * size_t(passes + 1)] - original[i]) < 1e-4f);
                // the fault this guards against: advancing on every pass ends it early
                CHECK(play(passes, false, rate, end).size() < shown.size());
            }
        }
    if (!g_failed) std::printf("held animation: ok\n");
    return g_failed != 0;
}
