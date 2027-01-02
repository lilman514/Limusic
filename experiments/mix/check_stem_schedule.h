// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_stagger.h"
#include "dj_balance.h"

namespace limusic::layers {
template<class Require>
void checkStemSchedule(Require require) {
    constexpr double center=4., beat=.5;
    {
        std::vector<Balance> gains(101,{1.,.75});
        Audio x(2*rate), y=x;
        x[rate]={0,.8f}; y[rate]={0,.7f};
        reserveHeadroom(gains,x,y,.5,1.5,[](double){return 1.;});
        require(gains[50].a==.93 && gains[50].b==.75*gains[50].a,"shared stereo headroom");
        require(gains[25].a==1. && gains[75].b==.75 && gains[49].a<1. && gains[51].a<1.,
                "headroom anticipates a peak and returns to unity");
        for (int i=1;i<101;++i) require(std::abs(gains[i].a-gains[i-1].a)<.031,"abrupt headroom change");
    }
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
    const auto variants=backingOptions(propose());
    int supported=0;
    for (const auto &v:variants) {
        if (!v.swap.carryBacking) continue;
        ++supported;
        const auto g=v.swap.curve(v.span,center-.5*beat,center,beat,0.,1.,0.,true);
        require(std::min(g.left.tone,g.right.tone)>.45,"missing second backing");
        require(g.left.bass>.99 && g.right.bass==0. && g.left.lead>.99 && g.right.lead==0.,
                "backing move changed a lead or bass gate");
        require(std::min(g.left.rhythm,g.right.rhythm)==0.,"backing move doubled the kit");
    }
    require(supported==2 && backingOptions({}).empty(),"unbounded backing variants");
    require(flat.drums==.5 && flat.music==7.5,"moved gates without evidence");
    prepare(2.,8.);
    const auto kit=longest();
    require(kit.drums>=2. && kit.music==flat.music,"missing pickup moved the wrong stem");
    prepare(2.,5.);
    const auto both=longest(), repeat=longest();
    require(both.drums>=2. && both.drums<center && both.music>center && both.music<=5.,
            "scheduled a missing pickup or a silent backing tail");
    require(repeat.drums==both.drums && repeat.music==both.music,"non-deterministic stem schedule");
    prepare(0.,8.);
    auto pickup=plan;
    pickup.beats=8;
    pickup.layerIntro=true;
    pickup.bassSwap=5.5;
    constexpr double exchange=6., lock=4.;
    const auto audition=[&] {
        return staggered(a,b,first.drums,second.drums,first,second,edge,edge,pair,pickup,
                         lock,7.9,exchange,beat,lock,0,report,[](const Slice &,const Slice &){return 0.;});
    };
    const auto prefixed=audition();
    require(std::any_of(prefixed.begin(),prefixed.end(),[](const Stagger &s) {
        return s.swap.drums==4.5 && s.swap.music==7.5;
    }),"pickup shortened the shared clock");
    report.leadSwap=7.2;
    report.vocalIn=7.4;
    pair.delayed=true;
    report.outgoingVoiceMeasured=true;
    require(audition().empty(),"silent lead gave permission for an early backing");
    for (int i=4*rate;i<7*rate;++i) {
        const float voice=float(.1*std::sin(2.*std::numbers::pi*420*i/rate));
        first.voice[i]={voice,voice};
        a[i].left+=voice;
        a[i].right+=voice;
    }
    const auto late=audition();
    require(late.size()==1 && late.front().swap.drums==exchange && late.front().swap.music>=lock &&
            late.front().swap.music<=exchange-2*beat,"missing isolated vocal over incoming backing");
    report.outgoingVoiceMeasured=false;
    require(audition().empty(),"unconfirmed vocal gate admitted a deferred pickup");
    pair.delayed=false;
    report.deepMix=false;
    require(propose().empty(),"ran stem search for a quick mix");
    report.deepMix=true;
    pair.clash=.90;
    require(propose().empty(),"stem scheduling bypassed the harmonic guard");
}
} // namespace limusic::layers
