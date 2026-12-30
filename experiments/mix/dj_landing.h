// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_tempo.h"
#include <algorithm>

namespace limusic::drop {
struct Energy {
    double level = 0, low = 0;
};

inline Energy power(const Edge &e, double start, double span) {
    Energy s;
    int n = 0;
    for (double t=start+.0625; t<start+span; t+=.125) {
        const auto &v = e.at(t);
        s.level += v.energy*v.energy;
        s.low += v.bass*v.bass;
        ++n;
    }
    return {e.rms*std::sqrt(s.level/std::max(1,n)), e.rms*std::sqrt(s.low/std::max(1,n))};
}

// The time fit ends at the planned source frame. All additional audio
// advances at native speed, including the handle after an instrumental loop.
inline int resumeFrame(const Blend &p, int frames) {
    return int(std::lround((p.cue+p.duration)*rate))-int(std::lround(p.duration*rate))+frames;
}

struct Landing {
    double fit=.5, sustain=-1.;
    int bars=0;
    double risk() const { return sustain<0. ? 0. : std::max(0.,.75-sustain); }
};

inline Landing landing(const Edge &a, const Edge &b, const Blend &p, double resume) {
    if (!(p.bpm>0 && p.duration>0 && resume>=0)) return {};
    const double beat=60./p.bpm;
    const double prefix=p.layerIntro ? p.duration-p.beats*beat : 0.;
    const double swap=p.swap ? p.bassSwap : p.center*p.duration;
    if (prefix>=p.duration || swap<prefix || swap>p.duration) return {};
    const double at=tempo::fraction(p,swap)*p.duration;
    const double da=beat*(p.leftSpan-prefix)/(p.duration-prefix), db=beat*p.rightSpan/p.duration;
    const double exit=p.start+prefix+(at-prefix)*da/beat;
    const double enter=p.cue+p.duration-p.rightSpan+at*db/beat;
    const double end=b.slices.size()/8.;
    if (std::min(da,db)<=0 || exit<8*da || exit>a.slices.size()/8. ||
        enter<0 || enter+8*db>end || resume+4*db>end) return {};
    const auto ref=power(a,exit-8*da,8*da);
    if (ref.low<.02 || ref.level<.05 || ref.low<.34*ref.level) return {};

    const auto match=[&](Energy e) {
        const auto fit=[](double x){ return std::min({1.,x,1.45/std::max(.01,x)}); };
        return std::min(fit(e.level/ref.level),fit(e.low/ref.low));
    };
    const auto first=power(b,resume,4*db);
    Landing result{std::min(match(power(b,enter,8*db)),match(first)),-1.,1};

    // A fill may drop a kick for one bar. Look for consecutive losses in
    // the same band, so a brief fill or a louder chorus costs no extra points.
    auto prior=first;
    for (int n=1;n<4 && resume+(n+1)*4*db<=end;++n) {
        const auto next=power(b,resume+n*4*db,4*db);
        const double hold=std::min({1.,std::max(prior.level,next.level)/ref.level,
                                       std::max(prior.low,next.low)/ref.low});
        result.sustain=n==1 ? hold : std::min(result.sustain,hold);
        prior=next;
        ++result.bars;
    }
    if (result.sustain>=0.) result.fit=std::min(result.fit,result.sustain);
    return result;
}

inline double continuity(const Edge &a, const Edge &b, const Blend &p) {
    return landing(a,b,p,p.cue+p.duration).fit;
}
} // namespace limusic::drop
