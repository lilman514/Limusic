// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_interlude.h"
#include "dj_fit.h"

inline bool checkInterlude() {
    using namespace limusic;
    using namespace limusic::layers;
    Audio a(10*rate),b=a,kitA=a,kitB=a;
    Parts first{a,{},a},second=first;
    PairFit pair;
    pair.canIsolate=pair.protect=true;
    pair.similarity=.75;
    pair.rhythm=.81;
    pair.phrase=.82;
    Blend p;
    p.beats=20;
    p.swap=true;
    p.duration=p.leftSpan=p.rightSpan=10.;
    p.bpm=120.;
    p.bassSwap=8.;
    p.dropAt=33.;
    Overlap o;
    o.deepMix=true;
    o.leadSwap=8.2;
    o.vocalIn=8.3;
    constexpr double beat=.5;
    auto prepare=[&] {
        p.bassSwap=tempo::beatTime(p,16);
        for (int i=0;i<int(a.size());++i) {
            const double clock=tempo::fraction(p,double(i)/rate)*p.beats;
            const float envelope=clock-std::floor(clock)<.22 ? 1.f : .12f;
            const float l=.12f*envelope*float(std::sin(.16*i));
            const float r=(clock<16 ? .035f : .18f)*envelope*float(std::sin(.32*i));
            const float lead=.14f*float(std::sin(.039*i));
            const float low=.11f*float(std::sin(.008*i));
            kitA[i]={l,l};
            kitB[i]={r,-r};
            first.voice[i]={lead,lead};
            first.bass[i]=second.bass[i]={low,low};
            second.voice[i]={lead,lead};
            a[i]={l+lead+low,l+lead+low};
            b[i]={r+lead+low,-r+lead+low};
        }
    };
    const auto plan=[&](double lock=0.) {
        Interlude part;
        part.plan(a,b,kitA,kitB,first,second,pair,p,p.bassSwap,beat,lock,o,fit);
        return part;
    };
    prepare();
    if (plan(1.).beats!=12 || plan(3.).beats!=8 || plan(5.).beats) return false;
    o.deepMix=false;
    if (plan().beats) return false;
    o.deepMix=true;
    pair.canIsolate=false;
    if (plan().beats) return false;
    pair.canIsolate=true;
    for (bool ramp:{false,true}) {
        p.tempoRamp=ramp;
        if (ramp) { p.leftSpan=9.9; p.rightSpan=10.1; }
        prepare();
        const double at=p.bassSwap;
        auto part=plan();
        if (part.beats!=16 || part.stage.method.arrangement!=Arrangement::Interlude ||
            part.stage.span.start<.1 || part.stage.span.finish>p.duration-.1 ||
            !(part.stage.swap.drums<at && part.stage.swap.music>at)) return false;
        const auto before=part.curve(at-1.,at,beat,0.,.86,.13);
        const auto after=part.curve(at+.6,at,beat,0.,.22,.94);
        if (before.left.bass<.99 || before.right.bass>.01 || before.left.tone<.99 ||
            before.right.tone>.01 || before.right.rhythm<.8 ||
            before.left.lead!=.86 || before.right.lead!=.13 ||
            after.left.bass>.01 || after.right.bass<.99 || after.left.tone<.99 ||
            after.left.lead!=.22 || after.right.lead!=.94) return false;
        MixTrial trial{};
        trial.locked=trial.lockedRun=7.;
        auto buried=trial;
        part.compare(buried,beat);
        if (!buried.veto) return false;
        double energy=0.;
        for (int i=0;i<int(a.size());++i) {
            const double t=double(i)/rate;
            const auto g=part.curve(t,at,beat,0.,1.,0.);
            Stereo out{float(kitB[i].left*g.right.rhythm),float(kitB[i].right*g.right.rhythm)};
            const auto dry=out;
            part.replace(i,out,kitB[i],0.,0.,g.right.rhythm);
            if (i>=int(std::lround(at*rate)) && (out.left!=dry.left || out.right!=dry.right)) return false;
            if (std::abs(out.left+out.right)>.00001 || !std::isfinite(out.left)) return false;
            if (t<at) energy+=power(out);
        }
        if (energy<.0005*at*rate) return false;
        auto shortRun=trial;
        shortRun.lockedRun=.25;
        part.compare(shortRun,beat);
        if (!shortRun.veto) return false;
        part.compare(trial,beat);
        if (trial.veto || trial.score>=0 || trial.interludeBeats!=16 || trial.interludeTo!=at ||
            trial.interludeFrom!=part.stage.span.start) return false;
    }
    second.voice=kitB;
    if (plan().beats) return false;
    second.voice=Audio(a.size());
    std::fill(kitB.begin(),kitB.end(),Stereo{.22f,.22f});
    if (plan().beats) return false;
    kitB.resize(rate);
    return !plan().beats;
}
