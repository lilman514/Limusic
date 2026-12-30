// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_loop.h"

inline bool checkLanding() {
    using namespace limusic;
    namespace loop=limusic::layers::loop;
    Edge a;
    a.period=.5;
    a.certainty=.95;
    a.rms=.16;
    a.last=44.;
    a.slices.resize(44*8);
    for (auto &s:a.slices) { s.energy=1.; s.bass=.5; }
    for (int i=0;i<88;++i) a.drums.push_back({.5*i,{.4,.2,.1},.6});
    auto b=a;
    Blend p;
    p.start=16.;
    p.bpm=120.;
    p.duration=p.leftSpan=p.rightSpan=8.;
    p.beats=16;
    p.bassSwap=4.;
    p.swap=true;
    const auto check=[&](double t){ return drop::landing(a,b,p,t); };
    if (check(8.).bars!=4 || check(8.).fit<.99) return false;
    // Identical entry beats. Only the bars after the first handoff change.
    const auto entries=[&]{ return entry::offsets(a,b,p,16.,1); };
    if (entries()!=std::vector<int>{2*rate}) return false;
    for (int i=14*8;i<18*8;++i) b.slices[i].bass=.05;
    if (entries()!=std::vector<int>{14*rate}) return false;
    b=a;
    const loop::Grid grid{p,8.};
    const auto length=[&]{ return loop::supportedLength(a,b,grid,8,30*rate); };
    if (length()!=32) return false;
    const int size=loop::frame(grid.at(32)+.32);
    const double resume=double(drop::resumeFrame(p,size))/rate;
    if (std::abs(resume-20.32)>1.e-6) return false;

    // One short fill followed by the kick returning, then a two-bar breakdown.
    const int fill=int(std::lround((resume+2.)*8));
    for (int i=fill;i<fill+16;++i) b.slices[i].bass=.05;
    if (check(resume).sustain<.85 || length()!=32) return false;
    for (int i=fill+16;i<fill+32;++i) b.slices[i].bass=.05;
    if (check(resume).fit>.45 || drop::continuity(a,b,p)<.99 || length()!=16) return false;
    b=a;
    for (int i=fill;i<fill+32;++i) b.slices[i].energy=.20;
    if (check(resume).sustain>.45 || length()!=16) return false;

    // A later entry into the same recording can clear the break.
    p.cue=10.;
    if (check(18.32).fit>.25 || check(26.32).fit<.99) return false;
    p.cue=18.32;
    if (drop::continuity(a,b,p)>.25) return false;
    p.cue=22.32;
    if (drop::continuity(a,b,p)<.99) return false;
    p.cue=15.;
    b.slices.resize(28*8);
    if (check(26.).bars!=1 || check(26.).sustain>=0. || check(28.).bars!=0 ||
        check(28.).fit!=.5 || length()!=0) return false;
    b=a;
    p.cue=2.+.55/rate;
    p.tempoRamp=true;
    p.leftSpan=7.84;
    p.rightSpan=8.16;
    const int warped=loop::frame(grid.at(32)+.32);
    if (drop::resumeFrame(p,warped)!=2*rate+1+warped ||
        check(27.70).bars!=4 || check(28.0).bars!=4) return false;
    for (auto &s:a.slices) s.bass=.01;
    if (check(12.).sustain>=0. || check(12.).fit!=.5) return false;
    p.bpm=0.;
    return check(10.).bars==0;
}
