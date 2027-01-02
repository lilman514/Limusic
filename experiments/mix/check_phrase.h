// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_phrase.h"

inline bool checkPhrase() {
    using namespace limusic;
    // Two equidistant phrases at 12 s and 20 s over the same unchanging pulse.
    const auto deck=[](double period,double anchor) {
        Edge e;
        e.period=period; e.certainty=.9; e.anchor=e.strongBeat=anchor; e.barConfidence=.8;
        e.last=64.; e.dropLimit=36.; e.rms=.15;
        e.slices.resize(8*64);
        for (auto &s:e.slices) {
            s.energy=1.; s.bass=.65; s.tonal=.8; s.chroma[0]=1.;
        }
        for (int i=-64;i<128;++i) {
            const double t=anchor+i*period;
            if (t>=0 && t<e.last) e.drums.push_back({t,{.3,.1,.1},.55});
        }
        return e;
    };
    const auto a=deck(.48,20.);
    auto b=deck(.50,0.);
    const auto base=drop::bracket(20.,16.,.48,.50,8,8);
    const auto hint=[](double t) {
        return QJsonObject{{"incomingPhrases",QJsonArray{QJsonValue(QJsonArray{t,t+1.,1.,1.})}}};
    };
    {
        auto pickup=drop::bracket(20.,16.,.5,.5,4,4);
        pickup.layerIntro=true;
        pickup.start-=5.; pickup.cue-=5.; pickup.duration+=5.;
        pickup.leftSpan+=5.; pickup.rightSpan+=5.; pickup.bassSwap+=5.;
        const auto core=phrase::sharedBars(pickup);
        if (core.layerIntro || core.start+core.leftSpan!=pickup.start+pickup.leftSpan ||
            core.cue+core.duration!=pickup.cue+pickup.duration ||
            core.bassSwap+core.start!=pickup.bassSwap+pickup.start) return false;
        auto singer=b, clutter=b;
        for (int i=16*8;i<18*8;++i) { singer.slices[i].voice=.7; clutter.slices[i].voice=.8; }
        if (phrase::loopFit(b,singer,16.,16.,.5,.5)<=phrase::loopFit(b,b,16.,16.,.5,.5)) return false;
        const auto gap=phrase::complement(singer,b,16.,16.,.5,.5,4,4);
        if (gap<.9 || phrase::complement(singer,clutter,16.,16.,.5,.5,4,4)>=gap) return false;
    }
    auto p=base;
    if (phrase::recurrence(b,12.,.5)!=0. || phrase::select(p,hint(20.),a,b,0) || p.cue!=base.cue) return false;
    for (int t:{12,20}) for (int i=0;i<8;++i) b.slices[t*8+i].voice=.85;
    if (phrase::placement(a,b,base,20.,12.)<=phrase::placement(a,b,base,20.,16.)) return false;
    const int options=phrase::select(p,{},a,b,0);
    if (options<2 || !p.shiftedBars || std::abs(p.dropAt-12.)>.0001 ||
        p.start!=base.start || p.bassSwap!=base.bassSwap || !p.tempoRamp) return false;
    const auto winner=p;
    p=base;
    if (!phrase::select(p,{},a,b,1,winner.cue) || p.cue!=winner.cue) return false;
    p=base;
    if (phrase::select(p,{},a,b,1,winner.cue+.4) || p.cue!=base.cue) return false;
    p=base;
    if (phrase::select(p,hint(14.),a,b,0)!=options || p.cue!=winner.cue) return false;
    p=base;
    if (phrase::select(p,hint(20.),a,b,0)!=options || std::abs(p.dropAt-20.)>.0001) return false;
    const double position=p.cue+p.duration-p.rightSpan+tempo::fraction(p,p.bassSwap)*p.rightSpan;
    if (std::abs(position-p.dropAt)>.0001 || std::abs(p.cue+p.duration-24.)>.0001) return false;
    for (int rank:{-1,options,options+1}) {
        p=base;
        if (phrase::select(p,{},a,b,rank)!=options || p.cue!=base.cue || p.shiftedBars) return false;
    }
    p=base;
    p.dropAt=0.;
    p.shiftedBars=true;
    if (!phrase::select(p,{},a,b,1) || p.dropAt!=0. || std::abs(p.cue-base.cue-4.)>.0001) return false;
    const auto rejected=[&](Blend plan,const Edge &entry) {
        const auto before=plan;
        return !phrase::select(plan,hint(20.),a,entry,0) && plan.cue==before.cue && plan.dropAt==before.dropAt;
    };
    p=base; p.layerIntro=true;
    if (!rejected(p,b)) return false;
    p=base; p.prependedBeats=4;
    if (!rejected(p,b)) return false;
    p=base; p.bpm=0.;
    if (!rejected(p,b)) return false;
    p=base;
    if (phrase::select(p,QJsonObject{{"incomingDuration",10.}},a,b,0)) return false;
    auto unsafe=b; unsafe.drums.clear();
    if (!rejected(base,unsafe)) return false;
    unsafe=b; unsafe.period=.62;
    if (!rejected(base,unsafe)) return false;
    unsafe=b;
    for (auto &s:unsafe.slices) s.energy=s.bass=.06;
    if (!rejected(base,unsafe)) return false;
    unsafe=b;
    for (auto &s:unsafe.slices) { s.chroma[0]=0.; s.chroma[1]=1.; }
    if (!rejected(base,unsafe)) return false;
    // A repeated tonal change can be useful without any lyric coverage.
    for (auto &s:b.slices) {
        if (s.voice>.5) { s.chroma[0]=0.; s.chroma[7]=1.; }
        s.voice=0.;
    }
    p=base;
    if (!phrase::select(p,{},a,b,0) || phrase::recurrence(b,12.,.50)<.9) return false;
    const auto instrumental=p;
    p=base;
    return phrase::select(p,hint(20.),a,b,0)>0 && p.cue==instrumental.cue;
}
