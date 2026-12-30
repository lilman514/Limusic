// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_exchange.h"
#include "dj_balance.h"
#include "dj_judge.h"

inline bool checkDoubleHits() {
    using namespace limusic;
    using namespace limusic::layers;
    const Treatment vocal{Method::Exchange,"live_remix",8.,Arrangement::Vocal};
    for (auto kind:{Arrangement::Standard,Arrangement::OutgoingMelody,Arrangement::Return,
                   Arrangement::Percussion,Arrangement::Interlude}) {
        auto single=vocal;
        single.arrangement=kind;
        if (DoubleHitMeter(single,true,rate).samples(0)) return false;
    }
    if (DoubleHitMeter(vocal,false,rate).samples(0)) return false;
    Blend p;
    p.beats=8;
    p.duration=4.;
    p.leftSpan=3.9;
    p.rightSpan=4.1;
    const auto cost=[&](int lag,int count=7,double rhythm=.6,double gain=1.,bool alternate=false) {
        DoubleHitMeter meter(vocal,true,4*rate);
        Channel ch;
        const auto pulse=[&](int bin,bool incoming) {
            const Stereo hit{.20f,.20f}, silence{};
            for (int i=bin*meter.hop;i<(bin+2)*meter.hop;++i) if (meter.samples(i)) {
                meter.capture(i,incoming ? silence : hit,incoming ? hit : silence,.6,rhythm,ch,ch,ch,ch);
                meter.measure(i,1.,gain,.03);
            }
        };
        for (int k=1;k<=count;++k) {
            const int bin=int(std::lround(tempo::beatTime(p,k)*rate/meter.hop));
            pulse(bin,false);
            pulse(bin+(alternate && k%2 ? -lag : lag),true);
        }
        return meter.penalty(p,tempo::beatTime(p,4),.5,0.,4.);
    };
    const double full=cost(7);
    if (full<=0. || full>.18 || cost(-7)!=full || cost(7,4)<=0. || cost(7,4)>=full) return false;
    if (cost(3) || cost(7,3) || cost(25) || cost(7,7,.6,1.,true)) return false;
    if (cost(7,7,.1) || cost(7,7,.6,.10)) return false;
    p.tempoRamp=true;
    return cost(7)==full && !cost(2);
}

inline bool checkLockedExchange() {
    using namespace limusic;
    using namespace limusic::layers;
    if (!checkDoubleHits()) return false;
    MixTrial ref{}, trial{};
    ref.level=ref.bass=.10;
    trial.shared=6;
    trial.lockedRun=2.5;
    trial.level=trial.bass=.12;
    if (!exchangeCheck(trial,ref,.375,2.5)) return false;
    trial.level=trial.bass=.08;
    if (exchangeCheck(trial,ref,.375,2.5) || !exchangeCheck(trial,ref,.375,.4)) return false;
    trial.shared=10;
    trial.lockedRun=3.7;
    trial.level=.135;
    if (exchangeCheck(trial,ref,.375,2.5)) return false;
    trial.bass=.16;
    if (!exchangeCheck(trial,ref,.375,2.5)) return false;
    const Sustain span{0.,6.,.8,.9};
    for (const double beat:{.28,.375,.5,.75}) {
        for (const double drums:{2.,4.}) {
            const Exchange swap{drums,6.-drums,.9};
            const auto gains=[&](double t,bool single=true) {
                return swap.curve(span,t,3.,beat,0.,.7,.1,single);
            };
            // Even with 35 ms between attacks, only the incoming kit plays at the swap.
            for (double offset:{-.035,0.,.035}) {
                const auto at=gains(drums+offset);
                if (at.left.rhythm!=0. || at.right.rhythm!=1.) return false;
            }
            auto previous=gains(drums-beat);
            if (previous.left.rhythm!=1. || previous.right.rhythm!=0.) return false;
            const auto overlay=gains(drums-beat,false);
            if (overlay.right.rhythm<.5) return false;
            for (int i=-300;i<=0;++i) {
                const auto g=gains(drums+i*.001);
                const double a=g.left.rhythm, b=g.right.rhythm;
                if (std::abs(a*a+b*b-1.)>1.e-9 || a>previous.left.rhythm || b<previous.right.rhythm ||
                    previous.left.rhythm-a>.07 || b-previous.right.rhythm>.07) return false;
                previous=g;
            }
        }
    }
    const Gains featured{1.,.2,.1,0.}, fading{0.,.24,.0,.1}, melody{0.,1.,.0,.1};
    if (exchangeSupport({featured,fading,1.}) || exchangeSupport({fading,featured,1.}) ||
        exchangeSupport({melody,featured,1.})!=1.) return false;
    // A quiet stem must stay at its intended ratio on either side of the exchange.
    const Audio main(rate,{.15f,0.f}), support(rate,{0.f,.036f});
    for (const bool old:{false,true}) {
        const auto levels=[&](double focus) {
            return balance(main,main,old ? support : main,old ? main : support,
                           rate/2,.4,0.,old ? .1 : .9,1.,true,focus);
        };
        const auto plain=levels(0.), overlay=levels(1.);
        if (plain.a!=plain.b || (old ? overlay.a/overlay.b : overlay.b/overlay.a)<2.) return false;
    }
    return true;
}
