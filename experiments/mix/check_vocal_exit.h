// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_lead.h"
#include "dj_balance.h"

template<class Decks,class Require>
void checkVocalExit(Require require) {
    using namespace limusic;
    using namespace limusic::layers;
    std::vector<Balance> gains(100);
    gains[40].a=2.5;
    gains[40].b=1.8;
    gains[90].a=1.7;
    smoothLeadBalance(gains,.6,1.2,&Balance::a);
    require(gains[40].a<=1.046 && gains[40].b==1.8 && gains[90].a==1.7 &&
            gains.front().a==1. && gains.back().a==1.,"abrupt balance correction on lead");
    Audio held(4*rate,{.075f,.075f}), quiet(held.size());
    constexpr LeadFade proposed{1.9475,2.0525};
    for (const double beat:{.30,60./162.27,.75}) {
        for (const double end:{2.08,3.}) {
            auto lead=incomingLead(held,2.,2.,beat,.1,end,true,false);
            const auto fade=outgoingLead(held,held,proposed,lead,2.,beat,.1,end);
            require(fade.start==lead.start && fade.finish==lead.finish && fade.finish<=end &&
                    fade.finish-fade.start>=.439 && fade.fall(fade.start)==1. && fade.fall(fade.finish)==0.,
                    "held voices lost their shared fade");
            for (int i=0;i<=1000;++i) {
                const double t=std::lerp(fade.start,fade.finish,i*.001);
                const double a=fade.fall(t), b=lead.gain(t);
                require(std::abs(a*a+b*b-1.)<1.e-9 && std::abs(a-lead.gain(fade.start+fade.finish-t))<1.e-9 &&
                        a-fade.fall(t+.02)<.1 && b-lead.gain(t-.02)<.1,"held voice power or rate mismatch");
            }
        }
    }
    Audio onset=held;
    std::fill_n(onset.begin(),2*rate,Stereo{});
    auto lead=incomingLead(onset,2.,2.,.4,.1,3.,true,false);
    const auto solo=outgoingLead(held,onset,proposed,lead,2.,.4,.1,3.);
    require(solo.finish<=2. && solo.finish-solo.start>.60 && lead.gain(2.)==1. && lead.gain(1.92)==0.,
            "old singer covered a clean attack");
    const auto breath=outgoingLead(quiet,onset,{1.988,2.012},lead,2.,.4,.1,3.);
    require(breath.start==1.988 && breath.finish==2.012,"measured vocal rest moved");
    auto ending=held;
    std::fill(ending.begin()+2*rate,ending.end(),Stereo{});
    const auto tail=outgoingLead(ending,quiet,proposed,lead,2.,.4,.1,3.);
    require(tail.fall(2.)==1. && tail.fall(2.03)==0.,"last syllable faded inside a natural ending");

    Decks d(false);
    d.report.wordplay.clear();
    d.report.measureTiming=true;
    d.report.phraseFlags=0;
    d.report.leadSwap=d.report.vocalIn=9.14;
    d.plan.bpm=162.27;
    d.plan.beats=27;
    d.plan.bassSwap=8.92;
    for (int i=8*rate;i<int(d.a.size());++i) {
        const float a=.14f*float(std::sin(.128*i)), b=.14f*float(std::sin(.256*i));
        d.first.voice[i]={a,a};
        d.second.voice[i]={b,b};
        d.a[i]={d.a[i].left+a,d.a[i].right+a};
        d.b[i]={d.b[i].left+b,d.b[i].right+b};
    }
    const auto json=d.run();
    require(json["exitLevelAtCue"].toDouble()>.07 && json["exitFadeSeconds"].toDouble()>.58 &&
            json["leadFall20ms"].toDouble(1.)<.18 && json["leadRise20ms"].toDouble(1.)<.18,
            "post-balance vocal handoff jumped");
    require(d.measure(9.22,9.26,.128)>.025 && std::abs(d.measure(9.50,9.58,.128))<.009 &&
            d.measure(9.02,9.06)>.016 && d.measure(9.50,9.58)>.10,
            "rendered vocal handoff lost a voice or left a tail");
}
