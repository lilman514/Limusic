// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_entry.h"
#include "dj_sections.h"
#include "dj_phrase.h"

namespace limusic {
Blend alternateCue(const Edge &a, const Edge &b, const Blend &base, double length, double intensity, int pass);

namespace refine {
// A reliable clock can cross a syncopated section that lacks sixteen kicks.
// Verify its actual percussion on both bars before adding any anchors.
inline Edge anchors(const Edge &edge, bool ending) {
    auto e=edge;
    const double step=drop::pulsePeriod(e);
    if (step<.305 || step>.65 || e.certainty<.68 || e.drums.empty()) return e;
    const double first=ending ? std::max(e.first+8*step,e.last-21.) : e.first+4*step;
    const double last=ending ? e.last-4*step : std::min(e.dropLimit,e.slices.size()/8.-16*step);
    const bool bars=e.barConfidence>=.25 && step==e.period;
    const double origin=bars ? e.strongBeat : e.anchor;
    const double bar=step*(bars ? 4 : 2);
    for (double t=origin+bar*std::ceil((first-origin)/bar); t<=last; t+=bar) {
        if (std::any_of(e.phrases.begin(), e.phrases.end(), [=](const Phrase &v) {
            return std::abs(t-v.time)<.065;
        })) continue;
        const double at=ending ? t-8*step : t;
        const auto u=entry::support(e,at,step), v=entry::support(e,at+4*step,step);
        if (std::min(u.grid,v.grid)<.35 || std::min(u.drum,v.drum)<.20 ||
            (house::kick(e,t)<.085 && pickup::pulse(e,t)<.48)) continue;
        e.phrases.push_back({t,step,std::min(e.certainty,.5*(u.grid+v.grid))});
    }
    return e;
}

struct Pivot {
    double exit, entry;
    bool withinBar(Pivot other,double beat) const {
        return std::max(std::abs(exit-other.exit),std::abs(entry-other.entry))<3.5*beat;
    }
};

inline Pivot pivot(const Blend &p) {
    const double prefix=p.layerIntro && p.bpm>0 ? p.duration-p.beats*60./p.bpm : 0.;
    const double t=tempo::fraction(p,p.swap ? p.bassSwap : p.center*p.duration);
    return {p.start+prefix+(t*p.duration-prefix)*(p.leftSpan-prefix)/(p.duration-prefix),
            p.cue+p.duration-p.rightSpan+t*p.rightSpan};
}

struct Option {
    Blend plan;
    Pivot where;
    double score;
};

// The exit and entry stay fixed as bars are added on either side. Reject
// a short-lived drop even if the mix itself could hide the loss of energy.
template<class Shape>
std::vector<Option> options(const Edge &a,const Edge &b,const Blend &base,double length,
                            double intensity,Shape shape) {
    std::vector<Option> result;
    const double end=std::min(length,a.last+.16);
    const auto original=pivot(base);
    const bool timed=base.beats>=8 && base.bpm>0;
    const double baseline=timed ? drop::continuity(a,b,base) : 0.;
    sections::candidates(a,b,base,length,16,shape,[&](Blend q,double da,double db,drop::Energy ref,
                                                       double lastVoice,double score) {
        const double gap=std::abs(std::log(da/db));
        if (gap>.053+.03*intensity) return;
        const auto [x,y]=pivot(q);
        if (x>original.exit+2*da || (a.grooveEnd && x>a.grooveEnd+da)) return;
        const bool same=timed && original.withinBar({x,y},da);
        if (same && base.beats>=32) return;
        int before=0, after=0;
        for (int n=4;n<=24;n+=4) {
            if (!drop::usableBar(a,b,x-n*da,y-n*db,da,db,ref)) break;
            before=n;
        }
        for (int n=4;n<=16;n+=4) {
            if (x+n*da>end || y+(n+4)*db>b.slices.size()/8.) break;
            const auto outgoing=drop::power(a,x+(n-4)*da,4*da);
            if (n>4 && outgoing.level<.40*ref.level) break;
            after=n;
        }
        if (before<4 || after<4) return;
        before=std::min(before,32-after);
        for (int n=before;n>=4 && n+after>=12;n-=4) {
            auto plan=drop::bracket(x,y,da,db,n,after);
            const double start=plan.cue+plan.duration-plan.rightSpan;
            if (same && plan.beats<base.beats+4) break;
            if (plan.cue<0 || start<0 || plan.duration>23. || plan.start<a.first+.2 ||
                plan.start+plan.leftSpan>end || plan.start+plan.leftSpan<lastVoice+.18 ||
                !pickup::earlyEnough(plan,length)) continue;
            const auto continuation=drop::power(b,plan.cue+plan.duration,4*db);
            if (continuation.level<.62*ref.level || continuation.low<.50*ref.low) continue;
            const double hold=drop::continuity(a,b,plan);
            if (hold<baseline-.12) continue;
            auto probe=plan;
            const auto risk=shape(probe,a,b,start,double(n)/plan.beats);
            if (risk.voice>.22 || risk.pitch>.31 || risk.energy>.8) continue;
            plan.dropFloor=q.dropFloor;
            const double merit=score+.40*hold+.016*plan.beats+.012*std::min(n,after)
                              -.60*risk.voice-.75*risk.pitch-.30*risk.energy;
            result.push_back({plan,{x,y},merit});
            break;
        }
    });
    return result;
}

// A syncopated track may have a verified clock but no run of four-on-the-floor
// kicks. Keep its phase and outgoing release, then try whole bars of the next
// track against earlier outgoing bars. Only separated renders may use this path.
template<class Shape>
std::vector<Option> barOptions(const Edge &a,const Edge &b,const Blend &base,double length,Shape shape) {
    std::vector<Option> result;
    if (base.beats<8 || base.bpm<=0 || base.layerIntro ||
        std::min(a.certainty,b.certainty)<.61 || !pickup::earlyEnough(base,length)) return result;
    const double beat=60./base.bpm, da=beat*base.leftSpan/base.duration, db=beat*base.rightSpan/base.duration;
    if (std::min(da,db)<.28 || std::max(da,db)>.9 || std::abs(std::log(da/db))>.075) return result;
    const auto original=pivot(base);
    const auto ref=drop::power(a,original.exit-4*da,4*da);
    const auto fit=drop::continuity(a,b,base);
    const auto threshold=std::max(.32,drums::similarity(a,b,base)-.13);
    const double shift=base.swap ? base.bassSwap : base.center*base.duration;
    const double u=tempo::fraction(base,shift);
    const auto bar=[&](const Edge &e,double start,double dt) {
        const auto evidence=entry::support(e,start,dt);
        return evidence.grid>=.22 && evidence.drum>=.10 && evidence.level>.035;
    };
    for (int extra=0;extra+base.beats<=32;extra+=4) {
        auto q=base;
        q.beats+=extra;
        q.start-=extra*da;
        q.leftSpan+=extra*da;
        q.rightSpan+=extra*db;
        q.duration+=extra*beat;
        if (q.start<a.first+.1 || q.duration>22.) break;
        if (extra && !bar(a,q.start,da)) break;
        q.shiftedBars=true;
        q.tempoRamp=std::abs(da-db)>.00025 && std::abs(q.duration-.5*(q.leftSpan+q.rightSpan))<.0001;
        const double at=(base.leftSpan*u+extra*da)/q.leftSpan;
        q.bassSwap=tempo::beatTime(q,at*q.beats);
        q.center=q.bassSwap/q.duration;
        // A confirmed drop can stay exactly where it is while earlier
        // instrumental bars open up space for staggered gates.
        if (extra && original.entry-extra*db>0.) {
            const double entry=base.cue+base.duration-base.rightSpan-extra*db;
            q.cue=entry+q.rightSpan-q.duration;
            if (entry>=b.first+.08 && q.cue>=0 && bar(b,entry,db) &&
                drop::usableBar(a,b,q.start,entry,da,db,ref)) {
                auto probe=q;
                const auto risk=shape(probe,a,b,entry,at);
                if (risk.voice<=.22 && risk.pitch<=.25 && risk.energy<=.65)
                    result.push_back({q,original,fit+.015*extra+drums::similarity(a,b,q)-risk.pitch-risk.voice});
            }
        }
        if (base.dropAt>0) continue;
        for (int move=4;move*db<=32.;move+=4) {
            const double take=original.entry+move*db;
            if (take>b.dropLimit || take+8*db>b.slices.size()/8.) break;
            const double cue=base.cue+base.duration-base.rightSpan+(move-extra)*db;
            q.cue=cue+q.rightSpan-q.duration;
            if (cue<0 || q.cue<0 || cue+q.rightSpan+3.25>b.slices.size()/8.) continue;
            if (!bar(b,take,db) || !bar(b,take-4*db,db)) continue;
            const double match=drums::similarity(a,b,q);
            const double hold=drop::continuity(a,b,q);
            if (match<threshold || hold<std::max(.48,fit-.13)) continue;
            const auto body=drop::power(b,take,4*db);
            if (body.level<.62*ref.level || body.low<.50*ref.low) continue;
            auto probe=q;
            const auto risk=shape(probe,a,b,cue,at);
            if (risk.voice>.22 || risk.pitch>.25 || risk.energy>.65) continue;
            const double value=match+.70*hold+.015*extra-.005*move
                              -.70*risk.pitch-.55*risk.voice-.45*risk.energy;
            result.push_back({q,{original.exit,take},value});
        }
    }
    return result;
}

template<class Shape>
Blend search(const Edge &a,const Edge &b,const Blend &base,double length,double intensity,
             int pass,Shape shape) {
    if (b.dropLimit<=0 || a.drums.empty() || b.drums.empty()) return {};
    auto choices=options(anchors(a,true),anchors(b,false),base,length,intensity,shape);
    const auto bars=barOptions(a,b,phrase::sharedBars(base),length,shape);
    choices.insert(choices.end(),bars.begin(),bars.end());
    for (auto &v:choices)
        v.score+=phrase::placement(a,b,v.plan,v.where.exit,v.where.entry);
    const Option *longer=nullptr;
    for (const auto &v:choices) {
        if (v.plan.beats<std::max(16,base.beats+4)) continue;
        if (!longer || v.score>longer->score) longer=&v;
    }
    if (pass==2) return longer ? longer->plan : Blend{};
    // Reproduce earlier picks deterministically, even if the player rejected
    // one of them. Neighbouring estimates of the same bar are one opportunity.
    std::vector<Pivot> tried{pivot(base)};
    if (longer) tried.push_back(longer->where);
    for (int round=3;round<=pass;++round) {
        const Option *best=nullptr;
        for (const auto &v:choices) {
            const double beat=60./v.plan.bpm;
            if (std::any_of(tried.begin(),tried.end(),[&](Pivot w){return w.withinBar(v.where,beat);})) continue;
            if (!best || v.score>best->score) best=&v;
        }
        if (!best) break;
        if (round==pass) return best->plan;
        tried.push_back(best->where);
    }
    return {};
}
} // namespace refine
} // namespace limusic
