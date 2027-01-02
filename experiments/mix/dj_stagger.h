// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_stem_schedule.h"
#include <optional>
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
                            double beat, double lock, int cue, const Overlap &report, Friction friction, double common=0.) {
    std::vector<Stagger> choices;
    if (!report.deepMix || !pair.canIsolate || pair.aligned>=.85 ||
        pair.clash>.62 || pair.rhythm<=.30 || p.beats<8) return choices;

    // A deferred handoff already protects the singer. Keep its low end and
    // both lead gates fixed even when the new backing can enter earlier.
    if (pair.delayed && (p.tempoRamp || !(report.phraseFlags&1) || !report.outgoingVoiceMeasured ||
                         report.leadSwap<center+.5*beat || report.vocalIn<report.leadSwap)) return choices;

    // The unwarped pickup is outside the shared clock.
    const int pivot=int(std::round(p.layerIntro ? (center-lock)/beat : tempo::fraction(p,center)*p.beats));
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
    constexpr int reach=schedule::Profile::reach;
    const schedule::Profile profile({a,kitA,left},{b,kitB,right},std::clamp(pivot,0,reach),
                                    std::clamp(int(p.beats)-pivot,0,reach),at);
    std::array<std::optional<Timbre>,reach+1> pickups, releases;
    std::array<std::optional<Stagger>,2> vocal;
    double bestVocal[2]{};
    for (int length : {4,8,12,16,20,24,28,32}) {
        if (length>p.beats || (sparse && length>8)) break;
        Treatment method{Method::Exchange,"stem_exchange",double(length)};
        Sustain span;
        if (!span.plan(method,pair,x,y,p,begin,end,center,beat,lock,cue,report.phraseFlags,friction)) continue;
        int before=0, after=0;
        for (int n=1;n<=reach;++n) {
            if (pivot-n>=0 && at(-n)>=span.start+.55*beat) before=n;
            if (pivot+n<=p.beats && at(n)<=span.finish-.55*beat) after=n;
        }
        if (!before || !after) continue;
        // Let a sustained vocal take the place of the outgoing kit or riff.
        // Keep one kit with its own sub and move only the backing around it.
        if (!sparse && length>=8 && span.compatibility>=.60 && span.color>=.45 &&
            report.leadSwap>=0. && report.vocalIn>=0. && report.phraseFlags) {
            for (int side : {0,1}) {
                if (pair.delayed && side) continue;
                const int room=side ? after : before;
                for (int n=2;n<=room;++n) {
                    auto &probe=side ? releases[n] : pickups[n];
                    if (!probe) {
                        if (side) probe.emplace(a,kitA,left,center,at(n));
                        else probe.emplace(b,kitB,right,at(-n),center);
                    }
                    const double support=probe->bed/(side ? out.bed : in.bed);
                    if (support<.48 || support>2.1) continue;
                    for (double pad : {.16,.42,.68}) {
                        Exchange swap;
                        swap.affinity=affinity;
                        swap.drums=center;
                        swap.music=at(side ? n : -n);
                        swap.carryBacking=true;
                        swap.musicSupport=pad;
                        const double heard=profile.leadSupport(swap,span,center,beat,common,
                                                               report.leadSwap,report.vocalIn);
                        if (heard<=0.) continue;
                        const double score=heard/(1.+profile.cost(swap,span,center,beat,common));
                        if (score>bestVocal[side]) {
                            bestVocal[side]=score;
                            vocal[side]=Stagger{method,swap,span};
                        }
                    }
                }
            }
        }
        if (pair.delayed) continue;
        const int lead=before-round%before;
        const int tail=after-(round/before+round%after)%after;
        for (bool kitFirst : {true,false}) {
            // When the drop has no percussion pickup, try the isolated backing
            // over the original kit. The low end still lands on the downbeat.
            const bool overDrop = p.dropAt>0. && !kitFirst;
            if (overDrop && (sparse || !report.phraseFlags || length<8 ||
                             span.compatibility<.6 || span.color<.45)) continue;
            std::optional<Exchange> best;
            double loss=0.;
            // Try the rotating phrase first. Keep it on ties and for weak evidence.
            for (int i=0;i<before;++i) {
                const int early=1+(lead+i-1)%before;
                if (!pickups[early]) pickups[early].emplace(b,kitB,right,at(-early),center);
                const auto &pickup=*pickups[early];
                const double incoming=kitFirst ? pickup.kit/in.kit : pickup.bed/in.bed;
                for (int j=0;j<(overDrop ? 1 : after);++j) {
                    const int late=overDrop ? 1 : 1+(tail+j-1)%after;
                    if (!releases[late]) releases[late].emplace(a,kitA,left,center,at(late));
                    const auto &release=*releases[late];
                    const double held=kitFirst ? release.bed/out.bed : release.kit/out.kit;
                    if (std::min(incoming,held)<(sparse ? .68 : .48) || std::max(incoming,held)>2.1) continue;
                    if ((kitFirst ? pickup.match(out) : release.match(in)) < (sparse ? .76 : .56)) continue;
                    Exchange swap;
                    swap.affinity=affinity;
                    swap.drums=kitFirst ? at(-early) : at(late);
                    swap.music=kitFirst ? at(late) : at(-early);
                    swap.kitSupport=std::clamp(.51-.15*std::min(incoming,held),.24,.46);
                    swap.musicSupport=.06+.25*span.color;
                    const double move=std::abs(early-lead)+std::abs(late-tail);
                    const double penalty=move>0. ? .012+.003*move : 0.;
                    const double score=profile.cost(swap,span,center,beat,common)+penalty;
                    if (!best || score<loss) {
                        best=swap;
                        loss=score;
                    }
                }
            }
            if (best) choices.push_back({method,*best,span});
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
    for (const auto &s:vocal) if (s) selected.push_back(*s);
    return selected;
}

// A one-kit handoff can leave too little of the other deck between hits.
// Audition a longer backing bed on the same faders, keeping the sub, kit and
// lead gates intact. The rendered sum still has to pass every exchange check.
inline std::vector<Stagger> backingOptions(std::vector<Stagger> stages) {
    const int count=int(stages.size());
    for (bool first : {true,false}) {
        for (int i=count-1;i>=0;--i) {
            auto next=stages[i];
            auto &swap=next.swap;
            if (swap.carryBacking || (swap.drums<swap.music)!=first || next.method.beats<8 ||
                swap.affinity<.68 || next.span.compatibility<.58) continue;
            swap.carryBacking=true;
            swap.musicSupport=.62+.26*next.span.color;
            stages.push_back(next);
            break;
        }
    }
    return stages;
}

// A standard exchange can pass the same timing tests even if a proposed
// alternate kit entrance fails. Include both orders when fitting a phrase.
template<class Friction>
std::vector<Stagger> phraseStages(std::vector<Stagger> choices,
        const Audio &a,const Audio &b,const Audio &kitA,const Audio &kitB,
        const Parts &first,const Parts &second,const Edge &x,const Edge &y,
        const PairFit &pair,const Blend &p,double begin,double end,double center,
        double beat,double lock,int cue,const Overlap &o,Friction friction) {
    if (pair.delayed) return {};
    if (!o.deepMix || !pair.canIsolate || pair.aligned>.85) return choices;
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
