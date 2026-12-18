// Layer input timing shared by the retained UI and its offline verifier.
#pragma once
#include <algorithm>
#include <cmath>

namespace abyss {
class LayerRepeat {
public:
    void Reset() { direction_=0; focus_=-1; held_=0; next_=.4; }
    int Tick(int direction,int focus,bool shift,double dt) {
        if (!direction) { Reset(); return 0; }
        direction=direction<0?-1:1;
        if (direction!=direction_ || focus!=focus_) {
            direction_=direction;focus_=focus;held_=0;next_=.4;
            return 0; // The discrete key-down is handled by the caller.
        }
        if (!std::isfinite(dt) || dt<=0) return 0;
        held_+=std::min(dt,.1); // Do not accumulate input while a frame is stalled.
        int delta=0;
        while (held_+1e-6>=next_) {
            // Repeat starts at 0.4 s. One SECOND OF REPEATING later is 1.4 s,
            // not one second after the initial key-down.
            delta+=direction_*(shift || next_+1e-6>=1.4 ? 5 : 1);
            next_+=.1;
        }
        return delta;
    }
private:
    int direction_=0,focus_=-1;
    double held_=0,next_=.4;
};
} // namespace abyss
