// The light a model is drawn with, between two logic steps (interp.cpp). The game works it out for each actor from the state the
// step ended with, so it was the same for every picture of a step while the model moved through them: beside a light that moves
// with him (the lantern on his belt) Link brightened towards the step's end and fell back at the next, 30 times a second.
// The game's dKy_tevstr_c begins with seven lights of 0x74 bytes: position (3 floats), direction (3), colour (4 bytes),
// attenuation (6 floats). Values are given as the guest has them read: no memory access here.
#pragma once
#include "effect_blend.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace interp {
constexpr int kModelLights = 7, kLightWords = 13, kModelLightWords = kModelLights * kLightWords;
constexpr uint32_t kLightStride = 0x74;
constexpr uint32_t model_light_offset(int word) { return uint32_t(word / kLightWords) * kLightStride + uint32_t(word % kLightWords) * 4; }

struct ModelLight { uint32_t w[kModelLightWords]; };

// `n` lights `to`, a share t of the way there from `from`. A light that jumped is another light: as it is at the end.
inline void mix_lights(const uint32_t* from, const uint32_t* to, uint32_t* out, int n, float t) {
    std::copy(to, to + n * kLightWords, out);
    for (int l = 0; l < n; l++) {
        const uint32_t *a = from + l * kLightWords, *b = to + l * kLightWords;
        uint32_t* o = out + l * kLightWords;
        bool same = true;
        for (int k = 0; k < 3; k++) same &= mixable(std::bit_cast<float>(a[k]), std::bit_cast<float>(b[k]));
        if (!same) continue;
        for (int k = 0; k < kLightWords; k++) {
            if (a[k] == b[k]) continue;
            if (k == 6) {  // the colour's four bytes
                o[k] = 0;
                for (int s = 0; s < 32; s += 8) o[k] |= uint32_t(mix_alpha(uint8_t(a[k] >> s), uint8_t(b[k] >> s), t)) << s;
            } else if (const float x = std::bit_cast<float>(a[k]), y = std::bit_cast<float>(b[k]); std::isfinite(x) && std::isfinite(y)) {
                o[k] = std::bit_cast<uint32_t>(mix(x, y, t));
            }
        }
    }
}
inline ModelLight mix_lights(const ModelLight& from, const ModelLight& to, float t) {
    ModelLight out;
    mix_lights(from.w, to.w, out.w, kModelLights, t);
    return out;
}

// The game keeps a light's position and direction as the camera sees them, and the camera moves in every picture. `l`, worked out
// under the view `from`, as `to` sees it: only then can it be blended with a light of `to`'s picture. (Views: the game's 3x4
// matrices, rows first; a turn and a shift.)
struct LightView { float m[12]; };
inline ModelLight seen_from(const ModelLight& l, const LightView& from, const LightView& to) {
    ModelLight out = l;
    for (int n = 0; n < kModelLights; n++)
        for (int v = 0; v < 2; v++) {  // position, direction
            uint32_t* w = out.w + n * kLightWords + v * 3;
            double p[3], world[3];
            for (int i = 0; i < 3; i++) p[i] = double(std::bit_cast<float>(w[i])) - (v ? 0.0 : double(from.m[i * 4 + 3]));
            if (!std::isfinite(p[0] + p[1] + p[2])) continue;
            for (int i = 0; i < 3; i++) world[i] = from.m[i] * p[0] + from.m[4 + i] * p[1] + from.m[8 + i] * p[2];
            for (int i = 0; i < 3; i++)
                w[i] = std::bit_cast<uint32_t>(float(to.m[i * 4] * world[0] + to.m[i * 4 + 1] * world[1] + to.m[i * 4 + 2] * world[2] + (v ? 0.0 : double(to.m[i * 4 + 3]))));
        }
    return out;
}
}  // namespace interp
