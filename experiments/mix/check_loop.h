// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_fit.h"
#include "dj_loop.h"
#include "check_loop_vocal.h"
#include "check_loop_bus.h"
#include "check_structure.h"
#include "check_landing.h"

inline bool checkDonors() {
    using namespace limusic;
    namespace loop=limusic::layers::loop;
    Blend p;
    p.start=4.;
    p.leftSpan=p.rightSpan=p.duration=8.;
    p.beats=16;
    const loop::Grid clock{p,8.};
    Edge a;
    a.slices.resize(100);
    for (auto &s:a.slices) {s.energy=.95;s.bass=.4;}
    for (int k=0;k<4;++k) a.drums.push_back({4.+.5*k,{.35,.12,.1},.55});
    if (loop::donor(a,clock,8,16,0)!=loop::Window{4,4} || loop::donor(a,clock,8,64,0).beats) return false;

    {
        Audio donor(2*rate,{.06f,-.06f}), bed(3*rate,{.11f,-.11f});
        loop::matchPart(donor,bed,rate,.5);
        if (donor[0].left!=.06f || donor[rate].left<.07f || donor[rate].left>.08f ||
            donor[rate].left!=-donor[rate].right) return false;
        if (loop::backingShare(donor,bed,rate,.5,2.)<.4 ||
            loop::backingShare(bed,bed,rate,.5,0.)>0.) return false;
        Audio quiet(2*rate);
        if (loop::backingShare(donor,quiet,0,.5,2.)>0.) return false;
    }

    {
        Audio part(8*rate,{.07f,.07f}), quiet(8*rate);
        if (loop::kitMatch(clock,part,0,part,quiet,true)<.99 ||
            loop::kitMatch(clock,part,0,part,quiet,false)>0. ||
            loop::kitMatch(clock,part,0,quiet,part,false)>0.) return false;
    }

    // A low bass fundamental still needs to inform the accompaniment choice.
    layers::Parts probes;
    probes.voice.resize(7*rate);
    probes.bass.resize(7*rate);
    for (int i=0;i<7*rate;++i) {
        const float v=float(.12*std::sin(2*std::numbers::pi*330*i/rate));
        const float l=float(.14*std::sin(2*std::numbers::pi*55*i/rate));
        probes.voice[i]={v,v};
        probes.bass[i]={l,l};
    }
    const auto test=loop::targets(clock,4,probes.voice,probes,{4.5,4.7});
    if (test[0].singing[0]!=0. || test[0].singing[5]<.9 ||
        test[0].voice[5].chroma[4]<.8 || test[0].bass[5].chroma[9]<.8) return false;

    // Identical splice handles leave harmony and rhythm as independent decisions.
    Audio part(3*rate,{.08f,-.02f});
    std::vector<loop::Bar> bars(2);
    for (int k=0;k<2;++k) {
        auto &s=bars[k];
        s.begin=k*rate;
        s.end=(k+1)*rate;
        s.grid=.8;
        s.music.rms=s.kit.rms=.08;
        s.music.bins[0]=s.kit.bins[0]=1.;
        for (auto &x:s.pitch) {x.tonal=1.;x.chroma[k]=1.;}
    }
    std::vector<loop::Target> next(4);
    for (auto &b:next) {
        b.kit=bars.back().kit;
        for (auto &v:b.voice) {v.tonal=1.;v.chroma[0]=1.;}
        b.bass=b.voice;
    }
    {
        auto target=next.front();
        target.foreground=target.backing=bars.front().music;
        auto hole=target.backing;
        hole.bins[0]=0.;
        if (loop::coverage(hole,target)>=loop::coverage(target.backing,target)) return false;
    }
    const auto select=[&] {
        const auto conflict=[](const Slice &x,const Slice &y){return x.chroma[1]*y.chroma[0];};
        return loop::chooseDonors(bars,next,part,part,{8,0},8,conflict);
    };
    {
        // Two harmonically equivalent donors. Only the earlier bar has
        // accompaniment across the whole incoming phrase.
        auto options=bars;
        auto goals=next;
        for (auto &s:options) s.music.bins.fill(.25);
        for (auto &t:goals) t.foreground=t.backing=options[0].music;
        options[1].music.bins[13]=0.;
        loop::Window reserve;
        const auto preferred=loop::chooseDonors(options,goals,part,part,{8,0},8,
            [](const Slice &,const Slice &){return 0.;},false,&reserve);
        if (reserve!=loop::Window{4,4} || preferred.music!=loop::Window{8,0}) return false;
    }
    bars[0].boundary=1.;
    if (select().gain!=0.) return false;
    for (bool vocal:{true,false}) {
        for (auto &b:next) { b.singing.fill(vocal ? 1. : 0.); b.low.fill(vocal ? 0. : 1.); }
        const auto d=select();
        if (d.music!=loop::Window{4,4} || d.kit!=loop::Window{8,0} || d.gain<.05 ||
            d.options!=6 || d.gain!=select().gain) return false;
    }
    bars[0].music.bleed=.5;
    if (select().safeBase || select().music!=loop::Window{4,0}) return false;
    bars[1].music.bleed=.5;
    if (select().music.beats) return false;
    bars[1].music.bleed=0.;
    bars[0].music.bleed=0.;
    bars[0].kit.bins[0]=0.;
    bars[0].kit.bins[8]=1.;
    const auto swap=select();
    if (swap.kit!=loop::Window{4,0} || swap.music!=loop::Window{4,4}) return false;
    for (auto &s:bars) s.kit.bleed=.8;
    const auto backing=loop::chooseDonors(bars,next,part,part,{8,0},8,
        [](const Slice &,const Slice &){return 0.;},true);
    if (select().music.beats || backing.kit.beats || !backing.music.beats || backing.safeBase) return false;
    for (int i=0;i<rate/100;++i) part[i]={-.08f,.02f};
    if (loop::seamFit(part,0,rate)>1.e-6 || loop::seamFit(part,rate,2*rate)<.999) return false;
    std::fill(part.begin(),part.end(),Stereo{});
    return loop::seamFit(part,0,rate)==.5;
}

inline bool checkLoopClock() {
    using namespace limusic;
    namespace loop=limusic::layers::loop;
    Blend p;
    p.start=16.;
    p.bpm=120.;
    p.duration=p.rightSpan=5.25;
    p.leftSpan=5.41;
    p.beats=8;
    p.layerIntro=true;
    p.bassSwap=3.25;
    Edge a,b;
    a.period=.52;
    b.period=.50;
    const auto same=[](double x,double y) {return std::abs(x-y)<.00001;};
    auto grid=[&] {return loop::clockFor(p,a,b,p.bassSwap);};
    const auto g=grid();
    if (!loop::reliable(g,3.25) || !same(g.leftTime(0),3.33) || !same(g.entry(),3.25) ||
        !same(g.at(-4),1.25) || !same(g.at(-8),-.83) || !same(g.at(8),7.25)) return false;
    if (loop::donorReach(g,8,rate)!=8 || loop::donorReach(g,8,8*rate)!=16) return false;
    b.last=16.;
    for (int i=0;i<8;++i) {
        a.drums.push_back({p.start+g.leftTime(i-8),{.25,0,0},.5});
        b.drums.push_back({g.entry()+i*.5,{.3,0,0},.5});
    }
    if (!loop::sharedPulse(g,a,b)) return false;
    for (auto &d:b.drums) d.time+=.12;
    if (loop::sharedPulse(g,a,b)) return false;
    p.rightSpan+=.1;
    if (loop::reliable(grid(),p.bassSwap)) return false;
    p.layerIntro=false;
    p.bpm=60./.51;
    b.anchor=.12;
    p.leftSpan=.12+7*.52+.24;
    p.rightSpan=.12+7*.50+.24;
    p.duration=.12+7*.51+.24;
    p.cue=.33;
    b.anchor=.12+p.cue+p.duration-p.rightSpan;
    p.bassSwap=.12+4*.51;
    if (!loop::reliable(grid(),p.bassSwap) || !same(grid().at(-4),.12) ||
        !same(grid().at(8),p.duration+5*.50-.24)) return false;
    p.bassSwap+=.025;
    if (loop::reliable(grid(),p.bassSwap)) return false;
    return true;
}

inline bool checkLoop() {
    if (!checkLoopBus() || !checkLoopVocal() || !checkLoopClock()) return false;
    if (!checkDonors() || !checkStructure() || !checkLanding()) return false;
    using namespace limusic;
    namespace loop=limusic::layers::loop;
    const auto same=[](Stereo a,Stereo b) {
        return std::abs(a.left-b.left)<1.e-6f && std::abs(a.right-b.right)<1.e-6f;
    };
    // Different signs and levels catch leakage or accidental mono conversion.
    if (!same(loop::upper({.625f,-.25f},{.25f,-.125f},{-.125f,.25f},{.125f,-.25f}),
              {.375f,-.125f})) return false;
    for (double weight:{0.,.01,.5,1.}) {
        if (loop::limit(.91,weight)!=1.) return false;
        for (double peak:{.99,1.,1.00001,1.18,4.}) {
            const double level=peak*loop::limit(peak,weight);
            if (level>1.+1.e-10 || level<.93) return false;
        }
    }
    Blend p;
    p.beats=16;
    p.duration=p.leftSpan=p.rightSpan=8.;
    p.bpm=120.;
    p.swap=true;
    const loop::Grid grid{p,8.};
    const auto frame=[&](int n) {return int(std::lround(grid.at(n)*rate));};
    Audio part(8*rate);
    for (int i=0;i<int(part.size());++i) {
        const float x=float(i)/(4*rate);
        // A unique ramp on each channel followed by a distinct live tail.
        part[i]=x<1 ? Stereo{.12f+.19f*x,-.32f+.14f*x} : Stereo{-.21f,.23f};
    }
    for (bool ramp:{false,true}) {
        p.tempoRamp=ramp;
        p.leftSpan=ramp ? 7.84 : 8.;
        p.rightSpan=ramp ? 8.16 : 8.;
        p.bassSwap=tempo::beatTime(p,8.);
        if (std::abs(grid.at(0)-p.bassSwap)>1.e-8 ||
            std::abs(grid.at(4)-(ramp ? 5.964375 : 6.))>1.e-8 ||
            std::abs(grid.at(8)-p.duration)>1.e-8 ||
            std::abs(grid.at(16)-p.duration-8*p.rightSpan/p.beats)>1.e-8) return false;
        const auto repeated=loop::repeat(part,grid,8,16,fit);
        if (int(repeated.size())!=frame(16)-frame(0) || repeated.empty()) return false;
        for (auto s:repeated)
            if (!std::isfinite(s.left) || !std::isfinite(s.right)) return false;
        const auto early=loop::repeat(part,grid,4,16,fit,0,4);
        if (early.size()!=repeated.size() || !same(early[rate/30],part[rate/30])) return false;
        try { loop::repeat(part,grid,4,16,fit,0,8); return false; }
        catch (const std::runtime_error &) {}
        if (ramp) continue;
        const int cycle=frame(8)-frame(0);
        constexpr int seam=15*rate/1000;
        if (!same(repeated.front(),part[frame(0)])) return false;
        for (int i=seam;i<cycle-seam;++i)
            if (!same(repeated[i],part[i]) || !same(repeated[cycle+i],repeated[i])) return false;
    }
    p.tempoRamp=false;
    p.bpm=160.;
    p.duration=p.leftSpan=p.rightSpan=6.;
    if (loop::sectionLength(grid,16,30*rate)!=64 || loop::sectionLength(grid,16,20*rate)!=32 ||
        loop::sectionLength(grid,16,12*rate)!=16 || loop::sectionLength(grid,4,8*rate)) return false;
    const int history=21*rate;
    Audio donor(history+int(p.duration*rate));
    donor[rate]={.5f,-.125f};
    const auto sixteen=loop::repeat(donor,grid,64,64,fit,history);
    if (sixteen.size()!=24*rate || !same(sixteen[rate],donor[rate])) return false;
    return true;
}
