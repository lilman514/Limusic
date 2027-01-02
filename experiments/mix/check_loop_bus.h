// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_loop_bus.h"

inline bool checkLoopBus() {
    using namespace limusic;
    namespace loop=limusic::layers::loop;
    Audio music(rate,{.10f,-.10f});
    for (int i=rate/2;i<3*rate/5;++i) music[i]={.038f,-.038f};
    music.back()={};
    loop::sustainPart(music,.5);
    if (music.front().left!=.10f || music.back().left!=0. || music[rate*55/100].left<=.038f) return false;
    for (auto s:music) if (s.left!=-s.right || s.left>.101f) return false;

    MixTrial riff{"stem_exchange",16,0.,.12,.08,.01};
    riff.lockedRun=6.; riff.locked=7.;
    auto masked=riff;
    masked.lockedRun=4.;
    const auto score=loop::quality(riff,.72,10.,.5);
    if (score<=loop::quality(masked,.72,10.,.5)) return false;
    masked=riff;
    masked.bass+=.05;
    if (score<=loop::quality(masked,.72,10.,.5)) return false;

    Audio a(rate,{.30f,-.30f}), b(rate,{.06f,.06f}), quiet(rate);
    const auto pair=loop::follow(a,a,a,b,rate/2,.5,.5,1.);
    const auto reverse=loop::follow(a,a,b,a,rate/2,.5,.5,1.);
    if (!(pair.b>1. && pair.b<=2.4 && pair.a==reverse.b && pair.b==reverse.a)) return false;
    const auto silent=loop::follow(quiet,quiet,quiet,quiet,rate/2,.5,.5,1.);
    if (silent.a!=1. || silent.b!=1.) return false;

    std::vector<layers::Balance> controls(51);
    controls[25]={2.4,1.};
    loop::smooth(controls);
    if (controls[25].a>1.20 || controls[25].b!=1.) return false;
    controls[25]={};
    b[rate/2]={1.f,-1.f};
    const loop::PeakReserve peaks(a,b,controls,.10,.90,false);
    const loop::PeakReserve single(a,b,controls,.10,.90,true);
    if (single.at(rate/2)<.86 || single.at(rate/2)>=1. ||
        single.at(rate/2+rate/100)!=1.) return false;
    if (peaks.at(rate/2)>=1. || peaks.at(rate/2-12)>=1. ||
        peaks.at(rate/2+rate/30)!=1. || peaks.at(0)!=1. || peaks.at(rate-1)!=1.) return false;
    for (int i=0;i<rate;++i) if (!(peaks.at(i)>=.80 && peaks.at(i)<=1.)) return false;
    return true;
}
