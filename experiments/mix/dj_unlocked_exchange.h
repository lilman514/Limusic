// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_balance.h"
#include "dj_judge.h"
#include "dj_lead.h"
#include "dj_reply.h"

namespace limusic::layers::unlocked {
struct Gates {
    double kit, bass, music, quality;
};

// Require one foreground hit, preceded by space on the outgoing deck.
// Neither a recurring beat nor a shared clock is assumed here.
inline std::vector<double> attacks(const Parts &a,const Parts &b,double center,double length) {
    std::vector<std::pair<double,double>> peaks;
    const int first=int(std::ceil(std::max(.65,center-1.5)*100));
    const int last=int(std::floor(std::min(length-.65,center+1.5)*100));
    for (int j=first;j<=last;++j) {
        const double t=.01*j;
        const double hit=leadRms(b.drums,t,t+.04);
        if (hit<.045 || hit<1.85*leadRms(b.drums,t-.04,t) ||
            hit<leadRms(b.drums,t+.01,t+.05) || hit<=leadRms(b.drums,t-.01,t+.03)) continue;
        const double prior=leadRms(a.drums,t-.14,t);
        const double oldKit=leadRms(a.drums,t-.6,t), newKit=leadRms(b.drums,t,t+.6);
        if (prior>.62*hit || oldKit<.014 || newKit<std::max(.016,.50*oldKit) || newKit>2.1*oldKit) continue;
        const double merit=unit(hit/.14)-.45*prior/hit-.22*std::abs(t-center);
        peaks.emplace_back(-merit,t);
    }
    std::sort(peaks.begin(),peaks.end());
    std::vector<double> selected;
    for (const auto &peak:peaks) {
        const double time=peak.second;
        if (std::none_of(selected.begin(),selected.end(),[&](double t) {return std::abs(t-time)<.23;}))
            selected.push_back(time);
        if (selected.size()==5) break;
    }
    return selected;
}

inline bool cleanGate(const reply::Track &singer,double at,bool observed) {
    if (!singer.quiet(at-.035,at+.035,.05)) return false;
    for (const auto &line:singer.lines) {
        if (line.onset()<at+.03 && line.release()>at-.03) return false;
        if (!observed && line.clear()) return false;
    }
    return true;
}

// One drum fader closes completely before the other opens. The drums,
// including the kick fundamental, never run on competing clocks.
inline Gains faders(const Gates &g,double off,double on,double t,bool incoming) {
    const auto turn=[&](double u) {
        const double p=incoming ? u : 1.-u;
        if (p<=0. || p>=1.) return unit(p);
        return std::sin(ease(p)*std::numbers::pi/2.);
    };
    const double kit=incoming ? ease((t-g.kit)/.012) : ease((g.kit-t)/.012);
    const double voice=incoming ? ease(.5+(t-on)/.06) : ease(.5+(off-t)/.06);
    return {kit,turn(.5+(t-g.music)/.38),turn(.5+(t-g.bass)/.105),voice};
}

inline Stereo contribution(const Stereo &dry,const Parts &parts,int i,const Gains &g,bool includeKit) {
    const auto &kit=parts.drums[i], &v=parts.voice[i], &low=parts.bass[i];
    const auto sum=[&](double total,double d,double voice,double bass) {
        return float(g.tone*total + ((includeKit ? g.rhythm : 0.)-g.tone)*d +
                     (g.lead-g.tone)*voice+(g.bass-g.tone)*bass);
    };
    return {sum(dry.left,kit.left,v.left,low.left),sum(dry.right,kit.right,v.right,low.right)};
}

// Listen only to the pitched material that would survive each fader.
// Reject a buried second deck, unresolved harmony or a prolonged clash.
template<class Friction>
bool compatible(const Audio &left,const Audio &right,const Parts &a,const Parts &b,
                Gates &g,double off,double on,Friction friction) {
    const int begin=int(std::min({g.music-.19,g.bass-.06,off-.03})*rate);
    const int end=int(std::max({g.music+.19,g.bass+.06,on+.03})*rate);
    if (begin<0 || end>int(left.size()) || end<=begin) return false;
    Audio first(end-begin), second(end-begin);
    for (int i=begin;i<end;++i) {
        const double t=double(i)/rate;
        first[i-begin]=contribution(left[i],a,i,faders(g,off,on,t,false),false);
        second[i-begin]=contribution(right[i],b,i,faders(g,off,on,t,true),false);
    }
    double cost=0, shared=0;
    int heard=0;
    for (int i=rate/16;i+rate/16<end-begin;i+=rate/8) {
        const double t=double(i)/rate;
        const auto x=leadRms(first,t-.0625,t+.0625), y=leadRms(second,t-.0625,t+.0625);
        if (std::min(x,y)<std::max(.012,.16*std::max(x,y))) continue;
        const auto p=pitchAt(first,i), q=pitchAt(second,i);
        if (std::min(p.tonal,q.tonal)<.22) continue;
        const double clash=friction(p,q);
        if (clash>.25) return false;
        for (int k=0;k<12;++k)
            shared+=p.chroma[k]*(q.chroma[k]+.4*(q.chroma[(k+5)%12]+q.chroma[(k+7)%12]));
        cost+=clash;
        ++heard;
    }
    if (heard<3 || cost>.075*heard || shared<.16*heard) return false;
    g.quality=.45*unit(shared/heard)+.35*unit(1.-cost/(.09*heard))+.20*unit(heard/8.);
    return g.quality>=.52;
}

inline bool audition(const Audio &left,const Audio &right,const Parts &a,const Parts &b,
                     const Gates &g,double period,Overlap &o,Audio &mix) {
    const double off=o.leadSwap, on=o.vocalIn;
    const double begin=std::min({g.music-.19,g.bass-.06,g.kit-.012,off-.03});
    const double end=std::max({g.music+.19,g.bass+.06,g.kit+.012,on+.03});
    const double columns=double(DeckDiagram::count)/left.size();
    DeckDiagram diagram;
    Meter meter;
    double excess=0;
    for (int i=0;i<int(mix.size());++i) {
        const double t=double(i)/rate;
        const auto x=contribution(left[i],a,i,faders(g,off,on,t,false),true);
        const auto y=contribution(right[i],b,i,faders(g,off,on,t,true),true);
        const double l=x.left+y.left, r=x.right+y.right;
        const double peak=std::max(std::abs(l),std::abs(r));
        const double knee=1.-.135*ease((t-begin)/.09)*ease((end-t)/.09);
        const double range=std::max(1.e-10,1.-knee);
        const double gain=peak>knee ? (knee+range*std::tanh((peak-knee)/range))/peak : 1.;
        if (peak>1.) excess+=(peak-1.)*(peak-1.);
        mix[i]={float(l*gain),float(r*gain)};
        meter.record(diagram,columns,i,2*power(x)*gain*gain,2*power(y)*gain*gain);
    }
    if (meter.longest<7 || meter.total<10) return false;
    for (double t=begin;t<end;t+=.12) {
        const double base=std::max(leadRms(left,t,t+.2),leadRms(right,t,t+.2));
        const double level=leadRms(mix,t,t+.2);
        if (level<std::max(.024,.57*base) || level>1.55*std::max(.045,base)) return false;
    }
    PairFit pair;
    pair.canIsolate=true;
    pair.harmony=g.quality;
    auto pick=judge({Method::Exchange,"stem_exchange",0.},pair,left,right,mix,g.bass,period,excess,begin,end);
    if (pick.level>.32 || pick.bass>.37 || pick.stress>.02) return false;
    pick.drumsAt=g.kit;
    pick.musicAt=g.music;
    pick.total=meter.total*.1;
    pick.longest=meter.longest*.1;
    pick.score-=.42*g.quality+.17*std::min(2.,pick.longest)+.08*std::min(3.,pick.total);
    o.trials.push_back(pick);
    if (o.winner>=0 && o.trials[o.winner].score<=pick.score) return false;
    o.winner=int(o.trials.size())-1;
    o.stemMix=true;
    o.total=pick.total;
    o.longest=pick.longest;
    o.drumsAt=g.kit;
    o.musicAt=g.music;
    o.exchange=g.bass;
    o.audibleAt=begin;
    o.stemAffinity=g.quality;
    o.diagram=diagram;
    if (o.measureTiming) measureLead(o,b.voice,mix,[&](double t) {return faders(g,off,on,t,true).lead;});
    return true;
}

template<class Friction>
bool render(Audio &left,const Audio &right,const Parts &a,const Parts &b,
            double center,double window,Overlap &report,Friction friction) {
    const double length=double(left.size())/rate;
    const double off=report.leadSwap, on=report.vocalIn;
    if (!report.deepMix || report.winner>=0 || length<2. || off<.16 || on<off || on>length-.16 ||
        on-off>1.2 || std::max(std::abs(center-off),std::abs(center-on))>2.6) return false;
    const int count=int(left.size()/reply::tick);
    const reply::Track singer(left,a.voice,count), next(right,b.voice,count);
    if (!cleanGate(singer,off,report.phraseFlags&1) || !cleanGate(next,on,report.phraseFlags&2)) return false;
    for (const auto &line:singer.lines)
        if (line.clear() && line.release()>off) return false;
    const auto hits=attacks(a,b,center,length);
    if (hits.empty()) return false;
    Overlap attempt=report;
    attempt.outgoingVoiceMeasured=std::any_of(singer.lines.begin(),singer.lines.end(),
        [off](const reply::Line &v) {return v.clear() && v.release()<=off;});
    const int round=std::max(0,report.refinementRound-1);
    const double reach=std::array{1.18,1.70,1.42,2.0,1.04,1.56}[round%6];
    Audio best, mix(left.size());
    for (int k=0;k<std::min(2,int(hits.size()));++k) {
        const double hit=hits[(round+k)%hits.size()];
        for (int side:{-1,1}) {
            const double bass=hit-side*(.15+.045*(round%3));
            const double music=hit+side*reach;
            if (music<.31 || music>length-.31 || bass<.2 || bass>length-.2 ||
                std::abs(music-off)<.12 || std::abs(music-on)<.12) continue;
            const double lower=leadRms(a.bass,bass-.45,bass), upper=leadRms(b.bass,bass,bass+.45);
            if (std::min(lower,upper)<.012 || upper<.44*lower || upper>2.0*lower) continue;
            Gates g{hit-.016,bass,music,0.};
            if (!compatible(left,right,a,b,g,off,on,friction)) continue;
            if (audition(left,right,a,b,g,window,attempt,mix)) {
                best.swap(mix);
                if (mix.empty()) mix.resize(left.size());
            }
        }
    }
    if (best.empty()) return false;
    left.swap(best);
    report=std::move(attempt);
    return true;
}
} // namespace limusic::layers::unlocked
