// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_pickup.h"

namespace limusic::pickup {
// Use absolute low-band RMS as well as beat confidence. A vocal build can
// have a perfectly regular pulse several bars before its first full kick.
inline double bassFloor(const Edge &e, double start, double beat) {
    const auto low = [&](double t, double span) { return outro::level(e, t, span).bass * e.rms; };
    double weakest = low(start, beat);
    for (int i = 0; i < 4; ++i)
        weakest = std::min(weakest, low(start + i*beat, 2*beat));
    return .55 * weakest + .30 * low(start, 4*beat) + .15 * low(start, .5*beat);
}

// When the first incoming beat is far below the last bar, try another
// attack on the same grid. Keep the outgoing exit and the incoming intro.
template<class Shape>
Blend strongerEntry(const Edge &a, const Edge &b, const Blend &plan, double strength, Shape shape) {
    if (!plan.layerIntro || plan.beats != 8 || plan.bpm <= 0) return plan;
    const double beat = 60. / plan.bpm, prefix = plan.duration - 8*beat;
    const double step = (plan.leftSpan-prefix)/8;
    const double leave = plan.start + prefix + 4*step;
    const double take = plan.cue + prefix + 4*beat;
    if (std::abs(step-a.period) > .001 || std::abs(beat-b.period) > .001) return plan;
    const double reference = a.rms * std::min(outro::level(a,leave-step,step).rms,
                                              outro::level(a,leave-4*step,4*step).rms);
    if (reference < .06) return plan;
    const auto level = [&](double t) {
        return b.rms * std::min(outro::level(b,t,beat).rms, outro::level(b,t,3*beat).rms);
    };
    if (level(take) >= .72*reference) return plan;
    const auto low = bassFloor(b,take,beat);
    double score = level(take)/reference + .12;
    Blend best = plan;
    for (int i = 1; i <= 12; ++i) {
        const double t = take + i*beat;
        if (t+8*beat >= b.last || t-plan.cue+4*beat > 24. ||
            plan.start-i*beat < a.first+.25) break;
        if (pulse(b,t) < .35 || (plan.swap && bassFloor(b,t,beat) < .85*low)) continue;
        const double value = std::min(1.,level(t)/reference) - .014*i - (i%4 ? .07 : 0.);
        if (value <= score) continue;
        const auto next = crossover(a,b,{leave,t,1.},plan.cue,true,strength,shape);
        if (!next.beats || (plan.swap && !next.swap)) continue;
        best = next;
        score = value;
    }
    return best;
}

// Refine the already verified clock rather than estimating a tempo from the build.
// Pull the pickup underneath the previous song so a later kick never delays the exit.
template<class Shape>
Blend drive(const Edge &a, const Edge &b, const Blend &plan, double strength, Shape shape) {
    if (!plan.layerIntro || plan.beats != 8 || !plan.swap || plan.bpm <= 0 ||
        std::min(a.bass, b.bass) < .38) return plan;
    const double beat = 60. / plan.bpm;
    const double prefix = plan.duration - 8*beat;
    const double step = (plan.leftSpan - prefix) / 8;
    const double x = plan.start + prefix + 4*step;
    const double y = plan.cue + plan.bassSwap;
    const double reference = outro::level(a, x - 4*step, 4*step).bass * a.rms;
    if (reference < .04 || std::abs(step-a.period) > .001 || std::abs(beat-b.period) > .001)
        return plan;
    const double original = bassFloor(b, y, beat);
    const bool losing = outro::level(a, x-step, step).bass*a.rms < .72*reference;
    if (!losing && original >= .84*reference) return plan;

    Blend best = plan;
    double score = std::min(1., original/reference) + (losing ? 0. : .25) + .12;
    for (int i = 0; i <= (losing ? 4 : 0); ++i) {
        const double leave = x-i*step;
        const double last = outro::level(a, leave-step, step).bass * a.rms;
        if (i && (last < .8*reference || pulse(a, leave-step) < .35 ||
                  outro::lastLead(a, leave-.25, x, 1.) > leave)) continue;
        for (int j = 0; j <= 12; ++j) {
            const double take = y+j*beat;
            if (take+8*beat >= b.last || take-plan.cue+4*beat > 24. ||
                leave-4*step-(take-4*beat-plan.cue) < a.first+.25) break;
            const double floor = bassFloor(b, take, beat);
            if (floor < .76*reference || pulse(b, take) < .35) continue;
            const double value = std::min(1.,floor/reference) + .25*std::min(1.,last/reference)
                               - .018*j - .025*i;
            if (value <= score) continue;
            auto candidate = crossover(a, b, {leave, take, 1.}, plan.cue, true, strength, shape);
            if (!candidate.swap) continue;
            score = value;
            best = candidate;
        }
    }
    return best;
}
} // namespace limusic::pickup
