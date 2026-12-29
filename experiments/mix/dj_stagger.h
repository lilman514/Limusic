// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_exchange.h"
#include <string_view>

namespace limusic::layers {
struct Stagger {
    Treatment method;
    Exchange swap;
    Sustain span;
};

// Keep the sub and the two vocal gates fixed. The isolated kit and the
// accompaniment can trade places at different distances on the same grid.
template<class Friction>
std::vector<Stagger> staggered(const Audio &a, const Audio &b, const Audio &kitA, const Audio &kitB,
                            const Parts &left, const Parts &right, const Edge &x, const Edge &y,
                            const PairFit &pair, const Blend &p, double begin, double end, double center,
                            double beat, double lock, int cue, const Overlap &report, Friction friction) {
    std::vector<Stagger> choices;
    if (!report.deepMix || !pair.canIsolate || pair.aligned>=.85 || pair.delayed ||
        pair.clash>.62 || pair.rhythm<=.30 || p.beats<8) return choices;

    const int pivot=int(std::round(tempo::fraction(p,center)*p.beats));
    const auto at=[&](int n) {
        return !p.tempoRamp ? center+n*beat :
            center+tempo::beatTime(p,pivot+n)-tempo::beatTime(p,pivot);
    };
    const Timbre out(a,kitA,left,std::max(begin,at(-4)),center);
    const Timbre in(b,kitB,right,center,std::min(at(4),end));
    if (std::min(out.kit,in.kit)<.018 || std::min(out.bed,in.bed)<.014) return choices;
    const double kitFit=out.match(in);
    const double affinity=.65*kitFit+.35*pair.similarity;
    if (affinity<.65 || kitFit<.55) return choices;
    const bool sparse=pair.similarity<.38;
    if (sparse && (kitFit<.84 || !report.phraseFlags || std::min(x.certainty,y.certainty)<.68)) return choices;

    const int round=std::max(0,report.refinementRound);
    for (int length : {4,8,12,16,20,24,28,32}) {
        if (length>p.beats || (sparse && length>8)) break;
        Treatment method{Method::Exchange,"stem_exchange",double(length)};
        Sustain span;
        if (!span.plan(method,pair,x,y,p,begin,end,center,beat,lock,cue,report.phraseFlags,friction)) continue;
        int before=0, after=0;
        for (int n=1;n<=12;++n) {
            if (pivot-n>=0 && at(-n)>=span.start+.55*beat) before=n;
            if (pivot+n<=p.beats && at(n)<=span.finish-.55*beat) after=n;
        }
        if (!before || !after) continue;
        // Cycle the pre- and post-handoff windows independently. The first
        // audition holds both parts for as long as this phrase supports.
        const int lead=before-round%before;
        const int tail=after-(round/before+round)%after;
        const double start=at(-lead), finish=at(tail);
        const Timbre pickup(b,kitB,right,start,center), release(a,kitA,left,center,finish);
        for (bool kitFirst : {true,false}) {
            if (p.dropAt>0. && !kitFirst) continue;
            const double incoming=kitFirst ? pickup.kit/in.kit : pickup.bed/in.bed;
            const double held=kitFirst ? release.bed/out.bed : release.kit/out.kit;
            if (std::min(incoming,held)<(sparse ? .68 : .48) || std::max(incoming,held)>2.1) continue;
            if ((kitFirst ? pickup.match(out) : release.match(in)) < (sparse ? .76 : .56)) continue;
            Exchange swap;
            swap.affinity=affinity;
            swap.drums=kitFirst ? start : finish;
            swap.music=kitFirst ? finish : start;
            // Leave room for the new featured part while preserving a quieter
            // supporting layer when both tracks share the same chord.
            swap.kitSupport=std::clamp(.51-.15*std::min(incoming,held),.24,.46);
            swap.musicSupport=.06+.25*span.color;
            choices.push_back({method,swap,span});
        }
    }
    // Audition a short, intermediate and long version of each order. Keep
    // separation time available for the next pair of cues.
    std::vector<Stagger> selected;
    for (bool kitFirst : {true,false}) {
        std::vector<Stagger> order;
        for (const auto &s:choices)
            if ((s.swap.drums<s.swap.music)==kitFirst) order.push_back(s);
        for (int i=0;i<int(order.size());++i)
            if (i==0 || i==int(order.size())-1 || i==int(order.size()/2))
                selected.push_back(order[i]);
    }
    return selected;
}

// A standard exchange can pass the same timing tests even if a proposed
// alternate kit entrance fails. Include both orders when fitting a phrase.
template<class Friction>
std::vector<Stagger> phraseStages(std::vector<Stagger> choices,
        const Audio &a,const Audio &b,const Audio &kitA,const Audio &kitB,
        const Parts &first,const Parts &second,const Edge &x,const Edge &y,
        const PairFit &pair,const Blend &p,double begin,double end,double center,
        double beat,double lock,int cue,const Overlap &o,Friction friction) {
    if (!o.deepMix || !pair.canIsolate || pair.delayed || pair.aligned>.85) return choices;
    for (const auto &m:treatments) {
        if (m.method!=Method::Exchange || m.arrangement!=Arrangement::Standard ||
            m.beats<8 || !pair.allows(m,0.) || (m.beats>16 && m.beats!=24 && m.beats!=p.beats)) continue;
        Stagger s{m};
        if (s.span.plan(m,pair,x,y,p,begin,end,center,beat,lock,cue,o.phraseFlags,friction) &&
            s.swap.plan(a,b,kitA,kitB,first,second,s.span,pair,p,center,beat))
            choices.push_back(s);
    }
    return choices;
}

// A separate stem count is not evidence of a useful remix. Pay for
// continuous shared beats only when two independently timed swaps survive.
inline double stagedCredit(const MixTrial &trial,const Exchange &swap,double beat,double through) {
    if (trial.veto || swap.affinity<.56 || swap.drums<0. || swap.music<0. ||
        through<1.5*beat || trial.shared<2.) return 0.;
    const double spread=unit(std::abs(swap.music-swap.drums)/(4.*beat));
    const double shared=unit(through/(4.*beat));
    const double clean=1.-ease((trial.stress-.025)/.045);
    return .48*swap.affinity*spread*shared*clean;
}
} // namespace limusic::layers
