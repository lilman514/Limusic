// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "check_tune.h"
#include "dj_mashup.h"
#include "dj_report.h"

inline bool checkMashup(bool old,int semitones) {
    using namespace limusic;
    using namespace limusic::layers;
    if (semitones && tune::binary().isEmpty()) return true;
    Audio a(8*rate), b=a;
    Parts first{a,a,a}, second=first;
    Blend p;
    p.duration=p.leftSpan=p.rightSpan=8.;
    p.beats=16;
    p.bpm=120.;
    Stagger stage{{Method::Exchange,"stem_exchange",12.}};
    stage.span.start=1.;
    stage.span.finish=7.;
    stage.swap={old?4.5:3.5,old?2.:6.,.91};
    const double from=old?4.8:2., to=from+1.05;
    for (int i=0;i<int(a.size());++i) {
        const double t=i/double(rate);
        const double phase=2.*std::numbers::pi*t*440.;
        const float v=t>=from && t<to ? float(.13*std::sin(phase)) : 0.f;
        const float guide=float(.18*std::sin(2.*phase*std::exp2(semitones/12.)));
        auto &source=old?first:second;
        source.voice[i]={v,v};
        (old?a:b)[i]={v,v};
        (old?b:a)[i]={guide,guide};
    }
    const auto &singer=old ? first.voice : second.voice;
    auto rival=singer;
    for (auto &v:rival) { v.left*=2.3f; v.right*=2.3f; }
    if (!vocalRoom(singer,rival).crowded() || vocalRoom(singer,singer).crowded()) return false;
    for (int i=0;i<int(rival.size());++i) {
        const float sub=float(.24*std::sin(i*(2.*std::numbers::pi*45./rate)));
        rival[i]={sub,sub};
    }
    if (vocalRoom(singer,rival).loss>.05) return false;
    const auto trial=[&](bool reject,int ms) {
        Mashup m;
        const auto friction=[reject](const Slice &,const Slice &) { return reject?.67:0.; };
        m.plan({stage},a,b,first.drums,second.drums,first,second,p,4.,.5,6.25,6.5,ms,friction);
        return m;
    };
    const auto m=trial(false,1700);
    if (m.isolated.empty() || m.shift!=semitones || m.outgoing!=old ||
        std::abs(m.from-from)>.025 || std::abs(m.to-to)>.025 ||
        !trial(true,1700).isolated.empty() || !trial(false,0).isolated.empty()) return false;
    Envelope g{{.75,.8,.9,.1},{.65,.7,.1,.2},1.};
    m.apply(g,from+.5,.5);
    const auto &v=old?g.left:g.right, &bed=old?g.right:g.left;
    if (v.lead!=1. || bed.lead!=0. || bed.tone!=1. || v.tone!=0. || bed.rhythm!=1.) return false;
    auto voice=old?first.voice:second.voice;
    for (int i=0;i<int(voice.size());++i) m.replace(i,voice[i],voice[i],1.);
    const auto s=pitchAt(voice,int((from+.5)*rate));
    if (s.chroma[9+semitones]<.8 || power(voice.front())!=0. || power(voice.back())!=0.) return false;
    Overlap o;
    o.trials.push_back({"live_remix",12.,0.,0.,0.,0.});
    o.trials[0].hybrid=true;
    o.trials[0].vocalShift=m.shift;
    o.winner=0;
    o.vocalSource=m.source;
    o.remixFrom=m.from;
    o.remixTo=m.to;
    o.remixOutgoing=old;
    o.drumsAt=m.stage.swap.drums;
    o.musicAt=m.stage.swap.music;
    QJsonObject r;
    reportMethod(r,{{"measureTiming",true}},o,p,0.);
    const auto d=r["mixDiagram"].toObject();
    return d["hybrid"].toBool() && d["vocalShift"].toInt(-5)==semitones &&
           d["remixOutgoing"].toBool()==old && r["vocalSource"]==d["vocalSource"];
}
