// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_balance.h"

namespace limusic::layers::loop {
// Match the repeated upper part to the one it replaces. Measure half a
// beat at a time, leaving transients and the new deck's sub untouched.
inline void matchPart(Audio &cycle,const Audio &incoming,int origin,double beat) {
    const int step=std::max(1,int(std::round(beat*rate*.5)));
    const int length=std::min(int(cycle.size()),int(incoming.size())-origin);
    if (origin<0 || length<step) return;
    std::vector<double> levels{1.};
    for (int x=step;x<length;x+=step) {
        double a=0.,b=0.;
        const int last=std::min(x+step,length);
        for (int i=x-step;i<last;i+=4) {
            a+=power(cycle[i]);
            b+=power(incoming[origin+i]);
        }
        const double floor=.0004*(last-x+step)/4.;
        const double desired=std::sqrt((b+floor)/(a+floor));
        const double level=std::lerp(1.,std::clamp(desired,.74,1.32),ease(std::min(a,b)/(3.*floor)));
        levels.push_back(std::clamp(level,levels.back()-.12,levels.back()+.12));
    }
    levels.push_back(levels.back());
    for (int k=int(levels.size())-2;k>0;--k)
        levels[k]=std::clamp(levels[k],levels[k+1]-.12,levels[k+1]+.12);
    for (int i=0;i<length;++i) {
        const double t=double(i%step)/step;
        const auto gain=float(std::lerp(levels[i/step],levels[i/step+1],ease(t)));
        cycle[i].left*=gain;
        cycle[i].right*=gain;
    }
}

// Let the next backing supply missing notes while waiting for its lead.
// Use the same fader for rendering and for the timeline.
inline double backingShare(const Audio &old,const Audio &next,int origin,double beat,double wait) {
    const int step=std::max(1,int(.25*beat*rate));
    const int end=std::min({int(old.size()),int(next.size())-origin,step*32});
    if (origin<0 || end<step) return 0.;
    double need=0.,weight=0.;
    for (int j=0;j+step<=end;j+=step) {
        double a=0., b=0.;
        for (int i=j;i<j+step;i+=6) {
            a+=power(old[i]);
            b+=power(next[origin+i]);
        }
        const double present=ease((std::sqrt(6.*b/step)-.010)/.035);
        need+=present*ease(1.-std::sqrt((a+.00001)/(b+.00001)));
        weight+=present;
    }
    return .48*ease(weight/8.)*std::max(ease((wait/beat-.5)/3.),ease(3.*need/std::max(1.,weight)));
}
} // namespace limusic::layers::loop
