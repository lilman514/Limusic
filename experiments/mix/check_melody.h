// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_layers.h"
#include "dj_fit.h"
#include <string_view>

namespace limusic::layers {
template<class Require>
void checkMelody(Require require) {
    Audio a(8*rate), b=a;
    Parts first{a,a,a}, second=first;
    for (int i=0; i<int(a.size()); ++i) {
        const double t=double(i)/rate;
        const auto tone=[t](int hz) { return float(std::sin(2.*std::numbers::pi*hz*t)); };
        const float u=t<3.75 ? .10f*tone(1760) : 0.f, v=t>4.25 ? .10f*tone(1760) : 0.f;
        const float x=.14f*tone(1530), y=.14f*tone(1610), low=.09f*tone(80);
        first.voice[i]={u,u}; second.voice[i]={v,v};
        first.drums[i]={x,x}; second.drums[i]={y,y};
        first.bass[i]=second.bass[i]={low,low};
        const float left=x+u+low+.15f*tone(440), right=y+v+low+.15f*tone(880);
        a[i]={left,left}; b[i]={right,right};
    }
    constexpr double center=4., beat=.5;
    Blend p;
    p.duration=p.leftSpan=p.rightSpan=8.;
    p.bpm=120.; p.beats=16; p.bassSwap=center; p.swap=true;
    PairFit pair;
    pair.canIsolate=true; pair.similarity=.75;
    Sustain span;
    span.start=.1; span.finish=7.9;
    require(MelodySwap::clean(a,first.voice,center,true) && MelodySwap::clean(b,second.voice,center,true),
            "melody swap refused measured breaths");
    require(!MelodySwap::clean(a,first.voice,2.,true),"melody swap cut through a held lead");
    for (bool outgoing : {true,false}) {
        Exchange swap;
        Remix part;
        part.kind=outgoing ? Arrangement::OutgoingMelody : Arrangement::IncomingMelody;
        const auto plan=[&](double clash) {
            return MelodySwap::plan(swap,part,a,b,first,second,first.drums,second.drums,span,p,pair,
                                    center,beat,center,center,[clash](const Slice &,const Slice &) {return clash;});
        };
        require(!plan(.50),"dissonant melody accepted");
        require(plan(0.) && part.to-part.from>=4.*beat,"lost a compatible melody phrase");
        const double at=.5*(part.from+part.to);
        const auto g=MelodySwap::curve(swap,span,at,center,beat,0.,at<center,at>=center);
        const auto &solo=outgoing ? g.left : g.right, &host=outgoing ? g.right : g.left;
        require(solo.tone>.999 && solo.lead==0. && solo.bass==0. && solo.rhythm==0.,
                "rival drums, bass or singer leaked into isolated melody");
        require(host.tone==0. && host.lead==1. && host.bass>.999 && host.rhythm>.999,
                "melody displaced the host voice or rhythm");
        Overlap report;
        part.publish(report);
        require(report.remixOutgoing==outgoing && report.remixFrom==part.from && report.remixTo==part.to,
                "incorrect melody direction or span");
    }
    Edge edge;
    edge.rms=.15; edge.certainty=.95; edge.period=beat;
    edge.slices.resize(100,{0,1,.6});
    const auto stages=[&](bool isolated,int round) {
        Overlap request;
        request.deepMix=true;
        request.refinementRound=round;
        request.phraseFlags=3;
        auto sparse=pair;
        sparse.similarity=.28;
        sparse.rhythm=.8;
        sparse.canIsolate=isolated;
        return staggered(a,b,first.drums,second.drums,first,second,edge,edge,sparse,p,
                         .1,7.9,center,beat,0.,0,request,[](const Slice &,const Slice &){return 0.;});
    };
    require(stages(false,0).empty(),"staggered a DSP-only pair");
    const auto early=stages(true,0), later=stages(true,1);
    require(early.size()==4 && later.size()==4,"isolated kit did not cover both compact orders");
    for (int i=0;i<int(early.size());++i) {
        const auto &s=early[i];
        const bool kitFirst=s.swap.drums<center;
        require(kitFirst==(s.swap.music>center) && s.swap.affinity>=.65 &&
                s.method.beats<=8,"stagger missed a handoff or exceeded local support");
        if (s.method.beats==8)
            require(later[i].swap.drums!=s.swap.drums || later[i].swap.music!=s.swap.music,
                    "repeated the same kit and backing clock");
        const auto before=s.swap.curve(s.span,center-.5*beat,center,beat,0.,1.,0.);
        const auto after=s.swap.curve(s.span,center+.5*beat,center,beat,0.,0.,1.);
        for (const auto &g:{before,after})
            require((g.left.rhythm<g.right.rhythm)==kitFirst && (g.left.tone>g.right.tone)==kitFirst,
                    "drums and backing switched together");
        require(before.left.bass>.99 && before.left.lead>.99 && before.right.lead==0. &&
                after.right.bass>.99 && after.right.lead>.99 && after.left.lead==0.,
                "swapping a kit moved a lead or doubled the sub");
        MixTrial heard{"stem_exchange",4,0.,0.,0.,0.};
        heard.shared=4;
        require(stagedCredit(heard,s.swap,beat,3*beat)>0 && stagedCredit(heard,s.swap,beat,0.)==0.,
                "shared beat evidence omitted from stagger ranking");
        heard.veto="test";
        require(stagedCredit(heard,s.swap,beat,3*beat)==0.,"rewarded a rejected swap");
    }
    const auto audition=[&](bool deep) {
        auto left=a, right=b;
        auto one=first, two=second;
        Overlap report;
        report.deepMix=deep;
        report.leadSwap=report.vocalIn=center;
        report.phraseFlags=3;
        mix(left,right,one,two,true,edge,edge,p,0,0,0.,[](const Slice &,const Slice &) {return 0.;},report,fit);
        int compact=0;
        for (const auto &t:report.trials)
            if (std::string_view(t.method)=="stem_exchange" && t.beats==4.) {
                require(t.drumsAt>0. && t.musicAt>0. && t.drumsAt!=t.musicAt,"lost stagger markers");
                compact|= t.drumsAt<t.musicAt ? 1 : 2;
            }
        require(compact==(deep ? 3 : 0),"missing reciprocal compact auditions");
        int directions=0;
        for (const auto &t : report.trials)
            if (std::string_view(t.method)=="melody_swap" && t.beats==16.) {
                require(t.locked>=4. && t.longest>=3., "isolated phrase was not audible on both decks");
                directions |= t.melodyOutgoing ? 1 : 2;
            }
        require(directions==(deep ? 3 : 0),"wrong melody auditions for analysis depth");
        require(report.winner>=0 && !report.trials[report.winner].veto,"vetoed a winning arrangement");
        for (int i=0; i<rate*8/100; ++i)
            require(left[i].left==a[i].left && left[left.size()-1-i].right==b[b.size()-1-i].right,
                    "melody swap changed the dry boundary");
    };
    audition(false);
    audition(true);
}
} // namespace limusic::layers
