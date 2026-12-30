// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_drop.h"

namespace limusic::sections {
// A quiet intro or a change of tempo can make a whole-window clock unreliable.
// Fit the kicks in each candidate phrase independently, then compare those grids.
inline void detect(Edge &e, bool ending) {
    if (e.drums.size()<16 || e.slices.empty()) return;
    std::vector<Drum> kicks;
    for (const auto &d:e.drums) if (d.energy[0]>=.085) kicks.push_back(d);
    const double end=ending ? e.last : e.slices.size()/8.;
    const int sign=ending ? -1 : 1;
    for (const auto &anchor:kicks) {
        const auto x=anchor.time;
        if (anchor.energy[0]<.105 || x<e.first+1.25 || x+1.25>end ||
            (ending ? x<end-21. : x>e.dropLimit)) continue;
        Phrase best;
        for (const auto &other:kicks) {
            const double step=sign*(other.time-x)/8.;
            if (step<.305 || step>.525) continue;
            int count=0, early=0;
            double power=0., residue=0., xy=0., xx=0.;
            for (int k=0;k<16;++k) {
                const double t=x+sign*k*step;
                auto hit=std::lower_bound(kicks.begin(),kicks.end(),t-.036,
                    [](const Drum &a,double v){ return a.time<v; });
                if (hit==kicks.end() || hit->time>t+.036) continue;
                power+=std::min(.4,hit->energy[0]);
                residue+=std::abs(hit->time-t);
                xy+=sign*k*(hit->time-x);
                xx+=k*k;
                ++count;
                if (k<8) ++early;
            }
            if (early<6 || count<13 || power<2. || residue/count>.018) continue;
            const double fitted=xy/xx;
            if (fitted<.305 || fitted>.525) continue;
            // Busy bass lines can support several apparent clocks. Respect a
            // reliable track tempo, including its half- and double-time readings.
            if (e.period>0 && e.certainty>=.60) {
                const double ratio=std::log2(fitted/e.period);
                if (std::abs(ratio-std::round(ratio))>.025) continue;
            } else if (count<15 || power<2.7 || residue/count>.011) continue;
            double off=0.;
            for (const auto &hit:kicks) {
                const double at=sign*(hit.time-x)/fitted;
                if (at<-.1 || at>15.1) continue;
                if (std::abs(at-std::round(at))>.18) off+=std::min(.4,hit.energy[0]);
            }
            if (off>power*(e.period>0 && e.certainty>=.60 ? 1.25 : .55)) continue;
            const double strength=.05*count+.04*power-5.*residue/count;
            if (strength>best.fit) best={x,fitted,strength};
        }
        if (best.fit>0) e.phrases.push_back(best);
    }
}

template<class Shape, class Visit>
void candidates(const Edge &a,const Edge &b,const Blend &fallback,double length,
                int carryBeats, Shape shape, Visit visit) {
    const double end=std::min(length,a.last+.16);
    const double lastVoice=outro::lastLead(a,std::max(0.,end-22.),end,1.);
    const double desired=fallback.start+fallback.center*fallback.leftSpan;
    for (const auto &[x,da,fitA]:a.phrases) {
        if (x+4*da>end || x+3.05>length || x+carryBeats*da-.18<lastVoice || x<desired-10.) continue;
        const auto ref=drop::power(a,x-8*da,8*da);
        if (ref.level<.04 || ref.low<.30*ref.level || drop::power(a,x-2*da,2*da).low<.5*ref.low) continue;
        for (const auto &[y,db,fitB]:b.phrases) {
            const double gap=std::abs(std::log(da/db));
            if (gap>.060 || y>b.dropLimit || y+16*db>b.slices.size()/8.) continue;
            const auto body=drop::power(b,y,8*db), pre=drop::power(b,y-4*db,4*db);
            if (body.level<.60*ref.level || body.level>1.7*ref.level || body.low<.54*ref.low) continue;
            const bool onset=pre.low<.72*body.low || pre.level<.65*body.level;
            const double hold=drop::floor(b,y,db,ref);
            if (hold<.47 || (b.at(y-.12).voice>.35 && b.at(y+.12).voice>.35)) continue;
            const int before=x-8*da>a.first+.25 && y-8*db>b.first+.1 ? 8 : 4;
            const int after=x+8*da<=end && drop::power(a,x,4*da).level>.55*ref.level ? 8 : 4;
            auto q=drop::bracket(x,y,da,db,before,after);
            const double cue=q.cue+q.duration-q.rightSpan;
            if (cue<0 || q.cue<0 || q.start<a.first+.2 || q.start+q.leftSpan>end ||
                !pickup::earlyEnough(q,length)) continue;
            const double match=drums::similarity(a,b,q);
            if (match<.50) continue;
            auto test=q;
            const auto risk=shape(test,a,b,cue,q.center);
            if (risk.voice>.22 || risk.pitch>.31 || risk.energy>.8) continue;
            const auto check=drop::landing(a,b,q,q.cue+q.duration);
            const double score=match+.38*std::min(1.,hold)+.24*onset+.2*(fitA+fitB)-.45*check.risk()
                -.04*std::abs(x-desired)-.003*y-3.*gap-.5*risk.pitch-.4*risk.voice;
            q.dropFloor=hold;
            visit(q,da,db,ref,lastVoice,score);
        }
    }
}

template<class Shape>
Blend match(const Edge &a,const Edge &b,const Blend &fallback,double length,Shape shape) {
    if (fallback.beats>=8 || a.phrases.empty() || b.phrases.empty()) return fallback;
    double best=-1.;
    Blend winner=fallback;
    // A queue scan cannot promise a separated vocal carry. Wait for the
    // final lead here. The later stem auditions can test an earlier handoff.
    candidates(a,b,fallback,length,0,shape,[&](const Blend &q,double,double,drop::Energy,double,double score) {
        if (score<=best) return;
        winner=q;
        best=score;
    });
    return winner;
}
} // namespace limusic::sections
