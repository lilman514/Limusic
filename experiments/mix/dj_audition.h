// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_refine.h"
#include <QJsonObject>
#include <algorithm>
#include <cmath>

namespace limusic::audition {
struct Search {
    int source = 0;
    bool local = false;
    int choices = 0, rank = -1;
    double shift = 0.;
};

// Grow the lead-in by complete bars while keeping the original drop,
// source release and native incoming resume sample. The added bars only
// need a clock on the first deck. The new kit comes from the incoming drop.
inline bool extendSection(Blend &p,const Edge &a,const Edge &b,double earliest,int round) {
    if (!p.swap || p.layerIntro || p.beats<8 || p.beats>=32 || p.bpm<=0 ||
        std::min(a.certainty,b.certainty)<.61 || a.drums.empty() || b.drums.empty()) return false;
    const double da=p.leftSpan/p.beats, db=p.rightSpan/p.beats;
    if (std::min(da,db)<.28 || std::max(da,db)>.80 || std::abs(std::log(da/db))>.075) return false;
    const double before=p.beats*tempo::fraction(p,p.bassSwap);
    if (p.beats-before<3.95 || std::abs(before-std::round(before))>.06) return false;
    const auto pivot=refine::pivot(p);
    const auto ref=drop::power(a,pivot.exit-4.*da,4.*da);
    int available=0;
    for (int beats=4;beats+p.beats<=32;beats+=4) {
        const double start=p.start-beats*da, incoming=p.cue+p.duration-p.rightSpan-beats*db;
        if (start<=std::max(earliest,a.first+.1) || incoming<0. ||
            p.cue<beats*60./p.bpm || p.duration+beats*60./p.bpm>22.) break;
        const auto bar=entry::support(a,start,da);
        const auto body=drop::power(a,start,4*da);
        if (bar.grid<.22 || bar.drum<.10 || body.level<std::max(.028,.54*ref.level) ||
            body.low<.34*ref.low) break;
        available=beats;
    }
    if (!available || before+available<11.9) return false;
    const int minExtra=std::max(4,int(std::ceil((11.95-before)/4.))*4);
    if (available<minExtra) return false;
    const int extra=available-4*(round%(1+(available-minExtra)/4));
    const double left=p.leftSpan, right=p.rightSpan, seconds=p.duration;
    p.beats+=extra;
    p.leftSpan=std::round((left+extra*da)*rate)/rate;
    p.rightSpan=std::round((right+extra*db)*rate)/rate;
    p.duration=std::round((seconds+extra*60./p.bpm)*rate)/rate;
    p.start+=left-p.leftSpan;
    p.cue+=seconds-p.duration;
    p.bpm=60.*p.beats/p.duration;
    p.bassSwap=tempo::beatTime(p,before+extra);
    p.center=p.bassSwap/p.duration;
    p.shiftedBars=true;
    p.prependedBeats=0;
    return true;
}

// Keep exploring the winning musical phrase even when the finite list of
// other cues runs out. Derive controls from the pass so replays are stable.
inline Search select(Blend &p, const QJsonObject &req, const Edge &a, const Edge &b,
                     double length, double offset, int pass) {
    if (pass < 2) return {};
    const double intensity = .01*std::clamp(req["intensity"].toInt(50), 0, 100);
    const auto candidate = [&](int step) { return alternateCue(a,b,p,length,intensity,step); };
    const double earliest = req["position"].toDouble() - offset + 8.;
    const int best = req["bestCuePass"].toInt();
    const bool loop=req["loopBars"].toInt()>0;
    // Recheck the winning grid before trying another source phrase. Never
    // move the outgoing release or change the tempo to fit the new entrance.
    const int previous=req["sectionRank"].toInt(-1);
    const bool revisit=loop && previous>=0 && (pass<=9 || pass%6==0);
    // After the first loop, audition a different vocal entry instead of
    // repeatedly stretching the same intro over a longer section.
    const bool freshLoop=loop && previous<0 && p.swap && (pass==6 || pass==9);
    if (req.contains("extendSection") && req["remaining"].toDouble(100.)>=6. &&
        (revisit || freshLoop || (!loop && pass>=4 && pass%3==1))) {
        Blend q=p;
        int source=0;
        if (best>=2 && best<pass) {
            const auto prior=candidate(best);
            if (prior.beats>=8 && prior.start>earliest) { q=prior; source=best; }
        }
        const double original=q.cue;
        q=phrase::sharedBars(q);
        const int rank=revisit ? previous : freshLoop ? (pass-6)/3 : (pass-4)/3;
        const double replay=revisit ? original+req["sectionShift"].toDouble() : -1.;
        const int count=phrase::select(q,req,a,b,rank,replay);
        const double shift=q.cue-original;
        if (rank<count && q.start>earliest && (!loop || q.swap) && (!revisit || (source==best &&
            std::abs(shift-req["sectionShift"].toDouble())<.0001))) {
            if (loop && q.beats*tempo::fraction(q,q.bassSwap)<7.95)
                extendSection(q,a,b,earliest,0);
            p=q;
            return {source,true,count,rank,shift};
        }
    }
    if (loop && p.swap && p.beats>=8) {
        int source=0;
        // Reuse the winning entry while exploring its first loop lengths.
        if (pass>9 || (best>=2 && best<pass)) {
            const int step=pass>9 ? pass/3-2 : best;
            auto next=candidate(step);
            if (next.beats && next.start>earliest && next.swap) { p=next; source=step; }
        }
        if (p.beats*tempo::fraction(p,p.bassSwap)<7.95)
            extendSection(p,a,b,earliest,0);
        return {source,true};
    }
    if (req["remaining"].toDouble(100.) >= 6.) {
        if (req["extendSection"].toBool() && (pass-2)%3==0 &&
            extendSection(p,a,b,earliest,(pass-2)/3)) return {0,true};
        const int step=req.contains("extendSection") && pass>=4 && pass%3==1 ? 2+(pass-4)/3 : pass;
        auto next = candidate(step);
        if (next.beats && next.start > earliest) {
            p = next;
            return {step,false};
        }
    }
    int source = 0;
    if (best >= 2 && best < pass) {
        auto selected = candidate(best);
        if (selected.beats && selected.start > earliest) {
            p = selected;
            source = best;
        }
    }
    // For free-time songs keep the two vocal anchors, cue and bass pivot
    // intact. Only change the rate of the backing handoff around them.
    if (p.beats < 8 || p.bpm <= 0.) {
        const double ratio = std::fmod(pass*.618033988749895, 1.);
        const auto x = a.at(p.start + p.center*p.leftSpan);
        const auto y = b.at(p.cue + p.duration - (1.-p.center)*p.rightSpan);
        const bool occupied = std::min(x.voice,y.voice)>.16;
        p.width = std::min(1., p.width * (.76 + (occupied ? .24 : .53)*ratio));
    }
    return {source,true};
}

inline void describe(QJsonObject &reply, const Search &search, const Overlap &o) {
    reply["cuePass"] = search.source;
    if (search.rank>=0) {
        reply["sectionChoices"]=search.choices;
        reply["sectionRank"]=search.rank;
        reply["sectionShift"]=search.shift;
    }
    reply["localSearch"] = search.local;
    reply["reusedStems"] = o.reusedStems;
    int trials = 0;
    for (const auto &t : o.trials)
        if (t.drumsAt>=0 && t.musicAt>=0) ++trials;
    reply["stageTrials"] = trials;
}
} // namespace limusic::audition
