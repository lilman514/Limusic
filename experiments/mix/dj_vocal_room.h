// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "engine.h"
#include <algorithm>
#include <cmath>

namespace limusic::layers {
// Score the actual time-fitted singer against the other deck's accompaniment.
// A strong sub by itself leaves plenty of room for the voice.
struct VocalBand {
    double mid=0., low=0.;
    double push(double sample) {
        mid+=.375759*(sample-mid);
        low+=.035983*(mid-low);
        return mid-low;
    }
};
struct VocalRoom {
    double loss=0.;
    int active=0, covered=0;
    bool crowded() const { return active>=5 && covered*4>=active*3; }
};

inline VocalRoom vocalRoom(const Audio &voice,const Audio &bed) {
    const int size=static_cast<int>(std::min(voice.size(),bed.size()));
    constexpr int chunk=rate/10;
    VocalBand vl,vr,bl,br;
    VocalRoom result;
    double worst=0.;
    for (int start=0;start+chunk<=size;start+=chunk) {
        double v=0., b=0.;
        for (int i=start;i<start+chunk;++i) {
            const double l=vl.push(voice[i].left), r=vr.push(voice[i].right);
            const double x=bl.push(bed[i].left), y=br.push(bed[i].right);
            v+=l*l+r*r;
            b+=x*x+y*y;
        }
        if (v<.012*.012*2*chunk) continue;
        ++result.active;
        if (b>4.*v) ++result.covered;
        const double cost=std::clamp((b-.70*v)/(b+v),0.,1.);
        result.loss+=cost;
        worst=std::max(cost,worst);
    }
    result.loss=.80*result.loss/std::max(1,result.active)+.20*worst;
    return result;
}
} // namespace limusic::layers
