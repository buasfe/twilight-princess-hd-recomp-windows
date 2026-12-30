#pragma once
#include <array>
#include <cstdint>
namespace button_glyphs {
void refresh(float scale);  // the game thread, before a screen is drawn; scale: the internal resolution's
// The renderer, binding a texture: `words` (its seven resource words), or `own` filled in for the picture to show in its place.
const uint32_t* texture_words(const uint32_t* words, std::array<uint32_t, 7>& own);
}
