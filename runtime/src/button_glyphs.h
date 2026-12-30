#pragma once
#include <array>
#include <cstdint>
namespace ss { struct Writer; struct Reader; }
namespace button_glyphs {
void refresh(float scale);  // the game thread, before a screen is drawn; scale: the internal resolution's
// The renderer, binding a texture: `words` (its seven resource words), or `own` filled in for the picture to show in its place.
const uint32_t* texture_words(const uint32_t* words, std::array<uint32_t, 7>& own);
// Save states: which of the game's pictures are buttons is learnt as the game loads them, so a state has to carry it.
void ss_save(ss::Writer& w);
void ss_load(ss::Reader& r);  // after the memory; a state without the list keeps the present one
}
