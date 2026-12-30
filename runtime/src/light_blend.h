// The light a model is drawn with, between two logic steps (interp.cpp). The game works it out for each actor from the state the
// step ended with, so it was the same for every picture of a step while the model moved through them: beside a light that moves
// with him (the lantern on his belt) Link brightened towards the step's end and fell back at the next, 30 times a second.
// The game's dKy_tevstr_c begins with seven lights of 0x74 bytes: position (3 floats), direction (3), colour (4 bytes),
// attenuation (6 floats). Values are given as the guest has them read: no memory access here.
#pragma once
#include "effect_blend.h"

#include <bit>

namespace interp {
constexpr int kModelLights = 7, kLightWords = 13, kModelLightWords = kModelLights * kLightWords;
constexpr uint32_t kLightStride = 0x74;
constexpr uint32_t model_light_offset(int word) { return uint32_t(word / kLightWords) * kLightStride + uint32_t(word % kLightWords) * 4; }

struct ModelLight { uint32_t w[kModelLightWords]; };

// `to`'s lights, a share t of the way there from `from`'s. A light that jumped is another light: as it is at the end.
inline ModelLight mix_lights(const ModelLight& from, const ModelLight& to, float t) {
    ModelLight out = to;
    for (int l = 0; l < kModelLights; l++) {
        const uint32_t *a = from.w + l * kLightWords, *b = to.w + l * kLightWords;
        uint32_t* o = out.w + l * kLightWords;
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
    return out;
}
}  // namespace interp
