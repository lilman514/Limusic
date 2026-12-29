// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_waveform.h"

inline bool checkWaveform() {
    using namespace limusic;
    using namespace layers;
    waveform::Bin opposite;
    opposite.add({.5f,-.3f},{-.5f,.3f});
    if (opposite.level(1.,1.)>.0001 || opposite.level(1.,0.)<.4) return false;

    int checks=0;
    const auto gate=[&](double edge,bool silent) {
        return waveform::search(1.,.27,.10,0,2*rate,[&](int i) {
            const bool first=double(i)/rate<edge;
            const float a=first ? .15f : .01f, b=silent ? 0.f : first ? .01f : .15f;
            return std::pair{Stereo{a,-a},Stereo{-b,b}};
        },[](double t,double shift) {
            const double f=ease(.5+(t-1.-shift)/.18)*std::numbers::pi/2.;
            return std::pair{std::cos(f),std::sin(f)};
        },checks);
    };
    if (gate(.92,true).seconds || checks) return false;
    const auto early=gate(.925,false), late=gate(1.075,false);
    if (early.seconds>=-.040 || late.seconds<=.040 || early.seconds<-.100 || late.seconds>.100 ||
        early.improvement<.065 || late.improvement<.065 || gate(1.,false).seconds || checks<60) return false;

    // Independent changes in each of the two stereo stem pairs.
    Audio a(4*rate),b(a),kitA(a),kitB(a);
    Parts parts{a,{},a};
    for (int i=0;i<int(a.size());++i) {
        const float x=(i%24<12 ? 1.f : -1.f);
        const float oldHit=x*(i<.94*rate ? .17f : .012f), newHit=x*(i<.94*rate ? .012f : .17f);
        const float oldBed=x*(i<3.075*rate ? .14f : .01f), newBed=x*(i<3.075*rate ? .01f : .14f);
        kitA[i]={oldHit,0}; kitB[i]={0,newHit};
        a[i]={oldHit,oldBed}; b[i]={newBed,newHit};
    }
    Exchange swap{1.,3.};
    Sustain span{.2,3.8};
    Overlap o;
    const auto attempt=[&]() {
        return waveform::adjust(o,swap,span,2.,.4,{a,kitA,parts,nullptr},{b,kitB,parts,nullptr},
            [&](double t) {return swap.curve(span,t,2.,.4,0.,0.,0.);});
    };
    if (attempt() || o.timingChecks || swap.drums!=1. || swap.music!=3.) return false;
    o.retime={1.,3.};
    if (attempt()<.065 || o.timingChecks<50 || swap.drums>.98 || swap.music<3.02) return false;
    const int checked=o.timingChecks;
    if (attempt() || o.timingChecks!=checked) return false;

    double cue=1.;
    if (waveform::loopFader(kitA,kitB,0,cue,.4,true,o)<=0. || cue>=1. || cue<.88) return false;
    return true;
}
