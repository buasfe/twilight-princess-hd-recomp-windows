// Where the HUD's buttons go. The game's cluster (upper right) is the Wii U's: X at the top, Y left, A right, B at the bottom.
// Each action's button, item, label, count and gauge move together to where the player's button for it is on the controller.
#pragma once
#include <array>

namespace hud_buttons {
enum Place { kSouth, kEast, kWest, kNorth, kElsewhere };  // the order of input_map's kPadA, kPadB, kPadX, kPadY
enum Action { kA, kB, kX, kY, kActions };
struct Point { double x, y; };
// the buttons' middles in the 16:9 layout's units
constexpr Point kAt[4] = {{623, 99}, {646, 76}, {600, 76}, {623, 54}};
constexpr Place kNative[kActions] = {kEast, kSouth, kNorth, kWest};
using Places = std::array<Place, kActions>;

// Each action's place, from the place of the button that does it. Two actions on one button, or one on none of the four (a
// shoulder button, the keyboard): what is left goes to the places left, its own first, so that nothing is drawn over another.
constexpr Places places(Places of) {
    bool taken[4] = {};
    Places out = {kElsewhere, kElsewhere, kElsewhere, kElsewhere};
    for (int a = 0; a < kActions; a++)
        if (of[a] != kElsewhere && !taken[of[a]]) out[a] = of[a], taken[of[a]] = true;
    for (int a = 0; a < kActions; a++)
        if (out[a] == kElsewhere && !taken[kNative[a]]) out[a] = kNative[a], taken[kNative[a]] = true;
    for (int a = 0; a < kActions; a++)
        for (int p = 0; p < 4 && out[a] == kElsewhere; p++)
            if (!taken[p]) out[a] = Place(p), taken[p] = true;
    return out;
}
constexpr Point shift(const Places& at, Action a) {
    return {kAt[at[a]].x - kAt[kNative[a]].x, kAt[at[a]].y - kAt[kNative[a]].y};
}
}  // namespace hud_buttons
