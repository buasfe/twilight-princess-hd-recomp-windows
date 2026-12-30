// The light on a model between two logic steps (runtime/src/light_blend.h).
#include "../src/light_blend.h"

#include <algorithm>
#include <cstdio>

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); g_failed++; } } while (0)
using namespace interp;
static uint32_t u(float f) { return std::bit_cast<uint32_t>(f); }
static float f(uint32_t w) { return std::bit_cast<float>(w); }

int main() {
    CHECK(model_light_offset(0) == 0 && model_light_offset(6) == 0x18 && model_light_offset(12) == 0x30);
    CHECK(model_light_offset(13) == 0x74 && model_light_offset(27) == 0xEC && model_light_offset(kModelLightWords - 1) < 0x32C);

    // The lantern at Link's side while he runs, at 120 fps: 20 units a step, model and light together. Their distance, which
    // is what his brightness follows, must not change from picture to picture.
    ModelLight a{}, b{};
    a.w[0] = u(-100), b.w[0] = u(-120), a.w[1] = u(64), b.w[1] = u(60);
    a.w[6] = 0x20406080, b.w[6] = 0x40406000, a.w[9] = u(1), b.w[9] = u(3);
    float least = 1e9f, most = 0, least_before = 1e9f, most_before = 0;
    for (int phase = 0; phase < 4; phase++) {
        const float t = (phase + 1) / 4.f, model = mix(-90, -110, t);
        const float d = std::fabs(f(mix_lights(a, b, t).w[0]) - model), was = std::fabs(f(b.w[0]) - model);
        least = std::min(least, d), most = std::max(most, d), least_before = std::min(least_before, was), most_before = std::max(most_before, was);
    }
    CHECK(most - least < .001f);
    CHECK(most_before - least_before > 14);  // the fault: with the step's own light it changed by three quarters of a step

    const ModelLight half = mix_lights(a, b, .5f);
    CHECK(f(half.w[1]) == 62 && f(half.w[9]) == 2 && half.w[6] == 0x30406040);
    const ModelLight end = mix_lights(a, b, 1);  // the last picture of a step is the game's own
    for (int k = 0; k < kModelLightWords; k++) CHECK(end.w[k] == b.w[k]);

    // THE FAULT, second part: the lights are kept as the camera sees them. Camera, model and lantern go 24 units a step together,
    // so seen from the camera nothing moves: the light must not either (it swung by three quarters of a step, 30 times a second).
    {
        auto view = [](float turn, float z) {  // looks along -z from (0, 0, z), turned about y
            const float c = std::cos(turn), s = std::sin(turn);
            return LightView{{c, 0, -s, s * z, 0, 1, 0, 0, s, 0, c, -c * z}};
        };
        auto put = [](const LightView& v, float x, float y, float z) {
            ModelLight l{};
            for (int i = 0; i < 3; i++) l.w[i] = u(v.m[i * 4] * x + v.m[i * 4 + 1] * y + v.m[i * 4 + 2] * z + v.m[i * 4 + 3]), l.w[3 + i] = u(v.m[i * 4]);
            return l;
        };
        for (float turn : {0.f, .1f}) {  // the camera going straight, and turning as it goes
            const LightView at0 = view(0, 0);
            const ModelLight was = put(at0, 5, 60, -107);
            for (int phase = 0; phase < 4; phase++) {
                const float t = (phase + 1) / 4.f;
                const LightView v = view(turn * t, -24 * t);
                const ModelLight step = put(v, 5, 60, -131), right = put(v, 5, 60, -107 - 24 * t), got = mix_lights(seen_from(was, at0, v), step, t);
                for (int k = 0; k < 6; k++) CHECK(std::fabs(f(got.w[k]) - f(right.w[k])) < .01f);
                if (turn == 0) CHECK(std::fabs(f(got.w[2]) + 107) < .01f);
                if (phase == 0) CHECK(std::fabs(f(step.w[2]) - f(right.w[2])) > 17);
            }
        }
    }

    // another light was chosen: nothing slides across the scene, and the other lights still blend
    ModelLight far = b;
    far.w[0] = u(5000), a.w[13] = u(10), far.w[13] = u(20);
    const ModelLight jumped = mix_lights(a, far, .5f);
    CHECK(f(jumped.w[0]) == 5000 && jumped.w[6] == far.w[6] && f(jumped.w[13]) == 15);
    // not a number: left as it is
    b.w[9] = 0x7FC00000;
    CHECK(mix_lights(a, b, .5f).w[9] == 0x7FC00000);
    if (!g_failed) std::printf("light blend: all checks passed\n");
    return g_failed != 0;
}
