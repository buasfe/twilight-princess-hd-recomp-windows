// Which pass comes next (interp.cpp). A logic step is shown in n+1 pictures: the logic pass (0) and n hold passes, which only
// draw. The game's speed used to follow the pictures: where they could not be drawn in time, at 120 fps the whole game ran in
// slow motion. Now the steps keep real time: a step that is late leaves out hold passes. The last one records the step the
// next one is blended from, so it goes last, and the step after one without it is drawn as it is (interp.cpp).
#pragma once
#include <algorithm>

namespace interp {
struct PassClock {
    static constexpr double kAllowed = 2;    // pictures it may be late: the ones waiting to be shown cover them; one more for the last one
    static constexpr double kGiveUp = 0.25;  // seconds late (loading) or early (a change of rate) after which it starts over
    double due = 0;                          // when the next pass should begin
    int n = -1;
    unsigned long long left_out = 0;

    // the pass after `phase` of `passes`, at `now`; `step`: a logic step's length (seconds)
    int next(double now, int phase, int passes, double step) {
        const bool same = passes == n;
        const double slot = step / (passes + 1);
        n = passes;
        if (!same || now - due > kGiveUp || due - now > kGiveUp) due = now;
        int p = same && phase < passes ? phase + 1 : 0;
        while (p > 0 && now - due >= (p < passes ? kAllowed : kAllowed + 1) * slot) p = p < passes ? p + 1 : 0, left_out++, due += slot;
        due += slot;
        return p;
    }
};
}  // namespace interp
