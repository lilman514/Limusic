// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_loop_balance.h"
#include "dj_loop_grid.h"

namespace limusic::layers::loop {
// A short riff can be masked at every kick even though its whole-bar
// average is strong. Lift the body between attacks on the isolated part,
// leaving the vocal, the sub and the original transients alone.
inline void sustainPart(Audio &part,double beat) {
    constexpr int step=rate/100;
    const int length=int(part.size()), radius=frame(.45*beat);
    std::vector<double> sum{0.}, levels{1.};
    for (int i=0;i<length;i+=step) {
        double total=0.;
        for (int j=i;j<std::min(i+step,length);j+=4) total+=power(part[j]);
        sum.push_back(sum.back()+4.*total);
    }
    const int width=std::max(1,radius/step),count=int(sum.size())-1;
    for (int k=1;k<count;++k) {
        const auto mean=[&](int half) {
            const int x=std::max(0,k-half),y=std::min(count,k+half);
            return (sum[y]-sum[x])/((y-x)*step);
        };
        const double bar=mean(width), body=mean(3);
        // Both ends of a loud 10 ms block must stay at unity. A centered
        // average alone can turn the next attack up as a quiet note ends.
        const double attack=std::max(sum[k]-sum[k-1],sum[k+1]-sum[k])/step;
        const double lift=std::sqrt((.78*bar+.0002)/(std::max(body,attack)+.0002));
        const double present=ease((body-.00016)/.0007);
        levels.push_back(std::lerp(1.,std::clamp(lift,1.,1.85),present));
    }
    levels.push_back(1.);
    for (int i=1;i<=count;++i) levels[i]=std::min(levels[i],levels[i-1]+.11);
    for (int i=count;i>0;--i) levels[i-1]=std::min(levels[i-1],levels[i]+.13);
    for (int i=0;i<length;++i) {
        const auto gain=float(std::lerp(levels[i/step],levels[i/step+1],double(i%step)/step));
        part[i].left*=gain;
        part[i].right*=gain;
    }
}

// With one deck carrying the sub and the other carrying a quieter riff,
// use the actual sum to level both contributions. Bound the rate of change
// and only recover a part with measurable signal.
inline Balance follow(const Audio &a,const Audio &b,const Audio &u,const Audio &v,
                      int index,double center,double beat,double amount) {
    if (amount<=0.) return {};
    const int half=frame(std::clamp(.10*beat,.04,.06));
    double old=0.,next=0.,left=0.,right=0.,cross=0.;
    const int start=std::max(0,index-half),end=std::min(int(a.size()),index+half);
    for (int i=start;i<end;i+=4) {
        old+=power(a[i]);
        next+=power(b[i]);
        left+=power(u[i]);
        right+=power(v[i]);
        cross+=u[i].left*v[i].left+u[i].right*v[i].right;
    }
    const double floor=.000225*((end-start+3)/4);
    const auto support=[&](double part,double other) {
        const double ratio=std::sqrt(.24*other/(part+floor));
        return std::lerp(1.,std::clamp(ratio,1.,2.4),ease((part-floor)/(3.*floor)));
    };
    const double x=(double(index)/rate-center)/beat;
    const double l=support(left,right),r=support(right,left);
    const double mix=left*l*l+right*r*r+cross*l*r;
    const double ref=std::lerp(old,next,ease(.5+x/4.));
    const double target=std::lerp(ref,std::max(old,next),.48*ease(1.-std::abs(x)/4.));
    const double match=std::clamp(std::sqrt((target+floor)/(std::max(0.,mix)+floor)),.72,1.38);
    return {std::lerp(1.,std::min(2.4,l*match),amount),std::lerp(1.,std::min(2.4,r*match),amount)};
}

inline void smooth(std::vector<Balance> &levels) {
    auto limit=[](Balance &a,Balance b) {
        a.a=std::min(a.a,b.a+.19);
        a.b=std::min(a.b,b.b+.19);
    };
    for (int i=1;i<int(levels.size());++i) limit(levels[i],levels[i-1]);
    for (int i=int(levels.size())-2;i>=0;--i) limit(levels[i],levels[i+1]);
}

// Compare alternate orchestrations of the same bars. Judge overload per
// unit of time, since longer windows accumulate more peak energy.
inline double quality(const MixTrial &t,double affinity,double seconds,double beat) {
    const double pressure=t.stress*std::sqrt(std::min(1.,8.*beat/seconds));
    const auto bars=[&](double duration) { return std::min(6.,duration/(4.*beat)); };
    return .36*std::sqrt(bars(t.lockedRun))+.18*std::sqrt(bars(t.locked))+.22*affinity
           -.9*t.level-.75*t.bass-2.*pressure-.08*t.score;
}

// Anticipate isolated summing peaks without holding down an entire beat.
// One envelope keeps the stereo image and the relative deck levels intact.
struct PeakReserve {
    static constexpr int step=rate/1000;
    std::vector<double> trim;
    PeakReserve(const Audio &u,const Audio &v,const std::vector<Balance> &levels,
                double start,double finish,bool solo) : trim(u.size()/step+2,1.) {
        // Two accompaniment parts can stack their peaks. A single riff
        // leaves more space for the kick to recover between attacks.
        const double minimum=solo ? .86 : .80;
        const double release=solo ? .035 : .022;
        const int window=rate/50;
        for (int i=std::max(0,frame(start));i<std::min(frame(finish),int(u.size()));++i) {
            const auto &a=levels[i/window], &b=levels[i/window+1];
            const double t=double(i%window)/window;
            const double x=std::lerp(a.a,b.a,t),y=std::lerp(a.b,b.b,t);
            const double peak=std::max(std::abs(x*u[i].left+y*v[i].left),
                                       std::abs(x*u[i].right+y*v[i].right));
            if (peak<=1.035) continue;
            const double scale=std::max(minimum,1.035/peak);
            for (int k=i/step;k<=i/step+1;++k) trim[k]=std::min(trim[k],scale);
        }
        for (int k=int(trim.size())-2;k>=0;--k) trim[k]=std::min(trim[k],trim[k+1]+.080);
        for (int k=1;k<int(trim.size());++k) trim[k]=std::min(trim[k],trim[k-1]+release);
        for (int k=0;k<int(trim.size());++k) {
            const double w=ease(std::min(k*.001-start,finish-k*.001)/.08);
            trim[k]=std::lerp(1.,trim[k],w);
        }
    }
    double at(int i) const {
        return std::lerp(trim[i/step],trim[i/step+1],double(i%step)/step);
    }
};
} // namespace limusic::layers::loop
