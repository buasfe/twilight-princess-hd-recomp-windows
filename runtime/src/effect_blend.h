// How effects are drawn between two logic steps (interp.cpp): particles, and the elements of the sky and weather packets
// (the black squares of the Twilight, rain, snow, clouds). Values are given as the guest has them read: no memory access here.
#pragma once
#include <cmath>
#include <cstdint>
#include <initializer_list>

namespace interp {
constexpr float kEffectJump = 300;  // further in a step: another particle in its place, or one that went round

inline float mix(float a, float b, float t) { return a + (b - a) * t; }
// an angle (65536 to a turn), the short way round
inline int16_t mix_angle(int16_t a, int16_t b, float t) { return int16_t(a + std::lround(int16_t(b - a) * t)); }
inline uint8_t mix_alpha(uint8_t a, uint8_t b, float t) { return uint8_t(std::lround(mix(a, b, t))); }
// what a value may be: a number the drawing code can use, that did not jump
inline bool mixable(float a, float b, float jump = kEffectJump) {
    return std::isfinite(a) && std::isfinite(b) && std::fabs(b - a) <= jump;
}
// Particles that live for one step (the lantern's halo, made again every step at its flame) are followed by their place in
// the emitter's list: only while the emitter makes the same number of them.
struct OneStep {
    static bool is(int age, int lifetime) { return age == 0 && lifetime <= 1; }
    static bool same(uint32_t made_before, uint32_t made_now) { return made_before == made_now && made_now > 0; }
};

// A counter the drawing code itself advances. A logic pass advances it from `before` to `after`; a hold pass draws it a share
// of a step further and leaves `after`. (Drawn again on every pass, the effects ran at N+1 times their speed.)
struct DrawCounter {
    float before = 0, after = 0, rate = 0;
    bool known = false;
    void logic(float from, float to) {
        const float d = to - from;
        if (!known || d * rate > 0 || rate == 0) rate = d;  // it went round: the same rate as before
        before = from, after = to, known = true;
    }
    // what to put there before a hold pass draws
    float hold(float now, int phase, int passes) const {
        return known && now == after ? before + rate * float(phase) / float(passes + 1) : now;
    }
};
}  // namespace interp
