// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_loop_donors.h"
#include "dj_drums.h"

namespace limusic::layers::loop {
// A pickup remains at native speed until the first locked beat. A partial
// first beat uses the measured incoming phase and the original deck periods.
inline Grid clockFor(const Blend &p,const Edge &a,const Edge &b,double center) {
    const double step=60./p.bpm;
    const double prefix=p.duration-p.beats*step;
    if (p.layerIntro) {
        if (p.tempoRamp || prefix<-.5/rate || std::abs(p.rightSpan-p.duration)>1./rate ||
            p.leftSpan<=prefix) return {p,0.};
        return {p,std::round((center-prefix)/step),prefix,(p.leftSpan-prefix)/p.beats,step};
    }
    if (p.tempoRamp || std::abs(prefix)<1./rate)
        return {p,std::round(p.beats*tempo::fraction(p,center))};
    double u=a.period, v=b.period;
    if (u<.56*v) u*=2.;
    if (v<.56*u) v*=2.;
    if (std::min(u,v)<.25 || std::max(u,v)>.85) return {p,0.};
    const double cue=p.cue+p.duration-p.rightSpan;
    const auto first=b.anchor+std::ceil((cue-b.anchor-.002)/v)*v;
    const double head=std::max(0.,first-cue);
    const double n=std::round((center-head)/step);
    const double tail=p.duration-head-(p.beats-1)*step;
    // Both source intervals must include exactly the same pickup and tail.
    if (tail<-.002 || std::abs(p.leftSpan-head-(p.beats-1)*u-tail)>.0001 ||
        std::abs(p.rightSpan-head-(p.beats-1)*v-tail)>.0001) return {p,0.};
    return {p,n,head,u,v};
}

inline bool reliable(const Grid &g,double center) {
    return g.pivot>=4 && g.pivot<g.p.beats && std::abs(g.at(0)-center)<=.006 &&
           g.leftStep()>.0 && g.rightStep()>.0 &&
           std::abs(std::log(g.leftStep()/g.rightStep()))<=.081;
}

// Distinct drum timbres can obscure a common kick pattern. Verify the
// low-band pulse on both sides over two complete bars, including the join.
inline bool sharedPulse(const Grid &g,const Edge &a,const Edge &b) {
    const double u=g.leftStep(), v=g.rightStep();
    const double x=g.p.start+g.leftTime(0), y=g.entry();
    if (x-8*u<a.first || y+8*v>b.last) return false;
    int matched=0;
    for (int n=0;n<8;++n) {
        const auto kick=[](const Edge &edge,double at,double period) {
            const double radius=std::min(.045,.10*period);
            const auto it=std::lower_bound(edge.drums.begin(),edge.drums.end(),at-radius,
                [](const Drum &d,double t){return d.time<t;});
            for (auto h=it;h!=edge.drums.end() && h->time<=at+radius;++h)
                if (h->energy[0]>=.085) return true;
            return false;
        };
        if (kick(a,x+(n-8)*u,u) && kick(b,y+n*v,v)) ++matched;
        else if (n==0 || n==4) return false;
    }
    return matched>=6;
}

// A shared kick grid needs a second check on the isolated instruments.
// Measure the kit that will actually play, or the outgoing kit just before
// the pivot when the next rhythm section takes over as a unit.
inline double kitMatch(const Grid &g,const Audio &left,int history,const Audio &right,
                       const Audio &repeat,bool native) {
    double worst=1.;
    for (int n:{0,4}) {
        const int x=frame(g.at(n)), y=frame(g.at(n+4));
        const int from=native ? history+frame(g.at(n-8)) : x-frame(g.at(0));
        const int to=native ? history+frame(g.at(n-4)) : y-frame(g.at(0));
        const auto &part=native ? left : repeat;
        if (from<0 || x<0 || to>int(part.size()) || y>int(right.size())) return 0.;
        const auto old=describe(part,part,from,to), next=describe(right,right,x,y);
        if (std::min(old.rms,next.rms)<.018 || std::min(old.bins[0],next.bins[0])<.18) return 0.;
        worst=std::min(worst,pattern(old,next));
    }
    return worst;
}

inline int donorReach(const Grid &g,int cycle,int room) {
    int reach=0;
    // Include two more bars for the isolated stems to compare across a fill.
    for (int k=4;k<=cycle+8;k+=4) {
        if (g.p.start+g.leftTime(-k)<.05 || -frame(g.at(-k))>room) break;
        reach=k;
    }
    return reach;
}
} // namespace limusic::layers::loop
