// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_stagger.h"

namespace limusic::layers {
template<class Require>
void checkStemSchedule(Require require) {
    constexpr double center=4., beat=.5;
    Blend plan;
    plan.duration=plan.leftSpan=plan.rightSpan=8.;
    plan.bpm=120.; plan.beats=16; plan.bassSwap=center; plan.swap=true;
    Edge edge;
    edge.rms=.15; edge.certainty=.95; edge.period=beat;
    edge.slices.resize(80,{0,1,.6});
    PairFit pair;
    pair.canIsolate=true; pair.similarity=.85; pair.rhythm=.8;
    Overlap report;
    report.deepMix=true;
    report.phraseFlags=3;
    Audio a(8*rate), b=a;
    Parts first{a,a,a}, second=first;
    auto prepare=[&](double kitStarts,double bedEnds) {
        for (int i=0;i<int(a.size());++i) {
            const double t=double(i)/rate;
            auto tone=[t](int hz) {return float(.12*std::sin(2.*std::numbers::pi*hz*t));};
            const auto x=tone(1400), y=t<kitStarts ? 0.f : tone(1500);
            first.drums[i]={x,x};
            second.drums[i]={y,y};
            const float left=x+(t<bedEnds ? tone(600) : 0.f), right=y+tone(800);
            a[i]={left,left}; b[i]={right,right};
        }
    };
    auto propose=[&] {
        return staggered(a,b,first.drums,second.drums,first,second,edge,edge,pair,plan,
                         .1,7.9,center,beat,0.,0,report,[](const Slice &,const Slice &){return 0.;});
    };
    auto longest=[&] {
        auto choices=propose();
        require(!choices.empty() && choices.size()<=6,"stem audition budget");
        for (const auto &s:choices)
            if (s.method.beats==16 && s.swap.drums<center) return s.swap;
        require(false,"missing supported staggered exchange");
        return Exchange{};
    };

    prepare(0.,8.);
    const auto flat=longest();
    require(flat.drums==.5 && flat.music==7.5,"moved gates without evidence");
    prepare(2.,8.);
    const auto kit=longest();
    require(kit.drums>=2. && kit.music==flat.music,"missing pickup moved the wrong stem");
    prepare(2.,5.);
    const auto both=longest(), repeat=longest();
    require(both.drums>=2. && both.drums<center && both.music>center && both.music<=5.,
            "scheduled a missing pickup or a silent backing tail");
    require(repeat.drums==both.drums && repeat.music==both.music,"non-deterministic stem schedule");
    report.deepMix=false;
    require(propose().empty(),"ran stem search for a quick mix");
    report.deepMix=true;
    pair.clash=.90;
    require(propose().empty(),"stem scheduling bypassed the harmonic guard");
}
} // namespace limusic::layers
