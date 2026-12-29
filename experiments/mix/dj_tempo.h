// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "engine.h"
#include <algorithm>
#include <cmath>

namespace limusic::tempo {
// The duration of a beat moves smoothly from the outgoing to incoming
// period. Integrating that curve gives one shared time for each beat.
inline double time(double fraction, double first, double last) {
    const double u = std::clamp(fraction,0.,1.);
    return first*u + (last-first)*u*u*u*(1.-.5*u);
}

inline double progress(double elapsed, double first, double last) {
    double u = std::clamp(2.*elapsed/(first+last),0.,1.);
    for (int i=0; i<3; ++i) {
        const double speed = first+(last-first)*u*u*(3.-2.*u);
        u = std::clamp(u+(elapsed-time(u,first,last))/speed,0.,1.);
    }
    return u;
}

inline double fraction(const Blend &p, double t) {
    return p.tempoRamp ? progress(t,p.leftSpan,p.rightSpan) : t/p.duration;
}

inline double beatTime(const Blend &p, double beat) {
    const double u = beat/p.beats;
    return p.tempoRamp ? time(u,p.leftSpan,p.rightSpan) : u*p.duration;
}
} // namespace limusic::tempo
