// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_methods.h"

namespace limusic::layers {
// Measure the rendered sum. A pair of strong decks can still cancel at
// the crossover. Compare quarter beats against both unmixed references.
struct Energy {
    double level=0, sub=0, l=0, r=0;
    void add(Stereo x) {
        level += power(x);
        l += .017*(x.left-l);
        r += .017*(x.right-r);
        sub += .5*(l*l+r*r);
    }
    void reset() { level=sub=0; }
};

// Compare the strongest rise in 10 ms drum energy at the actual warped
// beat, not the coarse pattern bins used to find compatible candidates.
inline int kitAttack(const Audio &kit, double at) {
    constexpr int step=rate/200;
    const int first=int(std::lround(at*rate))-14*step;
    if (first<0 || first+29*step>int(kit.size())) return -1;
    double previous=0., strongest=.012;
    int onset=-1;
    for (int k=0;k<28;++k) {
        const int start=first+k*step;
        double energy=0.;
        for (int i=start;i<start+2*step;i+=4) energy+=power(kit[i]);
        const double rms=std::sqrt(energy*2/step);
        if (k && rms-previous>strongest) {
            strongest=rms-previous;
            onset=start+step;
        }
        previous=rms;
    }
    return onset;
}

inline const char *exchangeCheck(const MixTrial &trial, const MixTrial &ref, double beat, double through) {
    // Meter bins are 100 ms. A brief swap needs a cleaner sum than the compact mix.
    if (through+.1 < 4.*beat) return "broken exchange";
    const bool sustained = trial.shared>=8 && trial.lockedRun+.1>=8.*beat;
    if (!sustained && (trial.level>ref.level || trial.bass>ref.bass ||
                       trial.level+trial.bass+.02>ref.level+ref.bass)) return "short exchange";
    if (trial.level>ref.level+.05 || trial.bass>ref.bass+.05) return "uneven exchange";
    return nullptr;
}

inline const char *bridgeCheck(const MixTrial &trial, const MixTrial &ref,
                              const Audio &a, const Audio &b, double center, double beat,
                              double through, double compatibility) {
    // One accented kick may briefly mask the other deck. Only accept
    // that exception with near-complete coverage across the full phrase.
    const bool covered=trial.beats>16 && trial.shared>=.90*trial.beats && trial.locked>=.90*trial.beats*beat;
    if (trial.lockedRun<8.*beat || trial.shared<8 || (through<4.*beat && !covered)) return "brief percussion";
    if (compatibility<.77) return "weak kit match";
    if (trial.level>.085 || trial.level>ref.level+.045) return "uneven level";
    if (trial.bass>.075 || trial.bass>ref.bass+.045) return "uneven bass";
    if (trial.stress>.018 || trial.stress>ref.stress+.010) return "percussion peaks";
    int matched=0;
    for (int n=-4;n<4;++n) {
        const double at=center+n*beat;
        const int x=kitAttack(a,at), y=kitAttack(b,at);
        if (x>=0 && y>=0 && std::abs(x-y)<=rate/50) ++matched;
        else if (!n) return "missed downbeat";
    }
    return matched>=6 ? nullptr : "drifting attacks";
}

inline MixTrial judge(Treatment m, const PairFit &fit, const Audio &a, const Audio &b,
                      const Audio &mix, double center, double beat, double excess,
                      double from, double to) {
    const int step = std::max(1,int(std::round(beat*rate/4)));
    const int at = int(std::round(center*rate));
    Energy x,y,z;
    double weight=0, level=0, bass=0, worst=0, prev=0, jumps=0;
    const int first = m.sustained() ? std::min(-16,int(std::floor((from-center)*rate/step))) : -16;
    const int last = m.sustained() ? std::max(16,int(std::ceil((to-center)*rate/step))) : 16;
    for (int k=first; k<last; ++k) {
        const int start = at+k*step;
        if (start < 0 || start+step > int(mix.size())) continue;
        x.reset();
        y.reset();
        z.reset();
        for (int i=start; i<start+step; ++i) {
            x.add(a[i]);
            y.add(b[i]);
            z.add(mix[i]);
        }
        const double t = (k+.5)/4.;
        const double focus = ease(1.-std::abs(t)/4.);
        const double w = .35+focus;
        const auto deviation = [&](double a, double b, double c) {
            const double ref = std::lerp(a,b,ease(.5+t/4.));
            const double target = std::lerp(ref,std::max(a,b),.48*focus);
            return std::clamp(std::sqrt((c+.0004*step)/(target+.0004*step))-1.,-1.,1.);
        };
        const double body = deviation(x.level,y.level,z.level);
        const double low = deviation(x.sub,y.sub,z.sub);
        level += w*std::abs(body)*(body < 0 ? 1.4 : .8);
        bass += w*std::abs(low)*(low < 0 ? 1.3 : .65);
        worst = std::max(worst,-(body+.4*low)*focus);
        if (weight) jumps += w*std::max(0.,std::abs(body-prev)-.13);
        prev = body;
        weight += w;
    }
    const double n = std::max(1.,weight);
    level = (level+.55*jumps)/n + .18*worst;
    bass /= n;
    const double stress = std::sqrt(excess/(8*beat*rate));
    const double cost = fit.cost(m) + 1.9*level + .95*bass + 6*stress;
    // Stable ties across insignificant floating point differences.
    return {m.name, m.beats, std::round(cost*1000.)/1000., level, bass, stress};
}
} // namespace limusic::layers
