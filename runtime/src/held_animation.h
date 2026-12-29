// The button highlight (dMeter2Draw_c::drawPikari) advances its animation inside its draw. Frame interpolation draws each
// logic step several times, so a pass that only draws (hold pass k of n) must not advance it for good.
#pragma once

namespace interp {
// What hold pass `phase` of `passes` adds to the stored frame for its own picture: its share of the step's `rate`. Only a
// logic pass goes past the animation's end (there it starts over or stops), so a hold pass waits at the end.
inline float held_advance(float frame, float rate, float end, int phase, int passes) {
    const float ahead = rate * float(phase) / float(passes + 1);
    return frame + ahead <= end ? ahead : frame < end ? end - frame : 0.0f;
}
}  // namespace interp
