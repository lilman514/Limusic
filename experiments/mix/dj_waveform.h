// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_balance.h"
#include "dj_interlude.h"

namespace limusic::layers::waveform {
// Stereo cross-power preserves phase cancellation that a pair of RMS
// traces would miss. Gain is effectively constant within each 5 ms bin.
struct Bin {
    double a=0, b=0, both=0;
    void add(Stereo left,Stereo right) {
        a+=power(left);
        b+=power(right);
        both+=left.left*right.left+left.right*right.right;
    }
    double level(double x,double y) const {
        return std::sqrt(std::max(0.,x*x*a+y*y*b+x*y*both));
    }
};

struct Shift {
    double seconds=0, improvement=0;
};

// Move a fader on the locked sources. Leave the audio samples, bass
// downbeat and the independently measured vocal boundaries in place.
template<class Samples,class Weights>
Shift search(double gate,double radius,double reach,int first,int last,
             Samples samples,Weights weights,int &checks) {
    constexpr int step=rate/200;
    const int begin=std::max(first,int(std::round((gate-radius)*rate)));
    const int end=std::min(last,int(std::round((gate+radius)*rate)));
    if (reach<.010 || end-begin<step*12) return {};
    std::vector<Bin> bins((end-begin)/step);
    double left=0,right=0;
    for (int k=0;k<int(bins.size());++k) {
        auto &v=bins[k];
        for (int i=begin+k*step;i<begin+(k+1)*step;++i) {
            const auto [a,b]=samples(i);
            v.add(a,b);
        }
        left+=v.a;
        right+=v.b;
    }
    if (std::min(left,right)<.006*.006*bins.size()*step) return {};

    // Penalize holes and stacked peaks against the louder source in each
    // bin. Strong attacks get extra weight so a new hit arrives intact.
    const auto cost=[&](double offset) {
        double residual=0, mass=0, previous=0;
        for (int i=0;i<int(bins.size());++i) {
            const auto &v=bins[i];
            const double ref=std::sqrt(std::max(v.a,v.b));
            const auto [x,y]=weights((begin+(i+.5)*step)/rate,offset);
            const double error=v.level(x,y)-ref;
            const double weight=1.+1.5*unit((ref-previous)/(.01+ref));
            residual+=weight*error*error;
            mass+=weight*ref*ref;
            previous=ref;
        }
        ++checks;
        const double motion=offset/reach;
        return residual/(mass+1.e-10)+.006*motion*motion;
    };
    const double baseline=cost(0.);
    double best=baseline,shift=0.;
    const auto test=[&](double delta) {
        if (std::abs(delta)>reach || std::abs(delta)<.003) return;
        const double value=cost(delta);
        if (value<best) { best=value; shift=delta; }
    };
    for (int i=1;i*.005<=reach;++i) { test(i*.005); test(-i*.005); }
    const double around=shift;
    for (int k=-2;k<=2;++k) if (k) test(around+.001*k);
    const double gain=(baseline-best)/(.018+baseline);
    if (gain<.065 || baseline-best<.002) return {};
    return {shift,unit(gain)};
}

// Match the high-pass paths used by Channel::stems, including the
// borrowed percussion in a stem interlude.
struct Source {
    const Audio &dry,&kit;
    const Parts &parts;
    const Interlude *borrowed;
    Channel l{},r{};
    Stereo sample(int i,bool drum) {
        const auto v=parts.voice[i], d=kit[i], b=parts.bass[i], x=dry[i];
        const Gains one{double(drum),double(!drum),0.,0.};
        l.highPassBacking=r.highPassBacking=true;
        Stereo y{float(l.stems(x.left,d.left,v.left,b.left,one)),
                 float(r.stems(x.right,d.right,v.right,b.right,one))};
        return borrowed && drum ? borrowed->percussion(i,y) : y;
    }
};

template<class Curve>
double adjust(Overlap &report, Exchange &swap, const Sustain &span, double center,double beat,
              Source a,Source b,Curve curve) {
    if (!report.retime.matches(swap.drums,swap.music)) return 0.;
    double improvement=0.;
    for (bool drum:{true,false}) {
        double &at=drum ? swap.drums : swap.music;
        const double original=at;
        const double reach=std::min({drum ? .22*beat : .30*beat,.135,
            at-span.start-.28*beat,span.finish-at-.28*beat,std::abs(at-center)-.45*beat});
        if (reach<.010) continue;
        const double radius=.65*beat;
        const int start=std::max(0,int(std::round((at-radius)*rate)));
        const int end=std::min(int(a.dry.size()),int(b.dry.size()));
        if (start>=end) continue;
        for (int i=std::max(0,start-rate/30);i<start;++i) { a.sample(i,drum); b.sample(i,drum); }
        const auto move=search(at,radius,reach,start,end,
            [&](int i) {return std::pair{a.sample(i,drum),b.sample(i,drum)};},
            [&](double t,double delta) {
                at=original+delta;
                const auto e=curve(t);
                return drum ? std::pair{e.left.rhythm,e.right.rhythm} : std::pair{e.left.tone,e.right.tone};
            },report.timingChecks);
        at=original+move.seconds;
        improvement=std::max(improvement,move.improvement);
    }
    return improvement;
}

inline double loopFader(const Audio &repeat,const Audio &incoming,int begin,double &cue,double beat,
                        bool drum,Overlap &report,double share=0.) {
    // For the backing only the beginning of the fade can move. The final
    // downbeat must land on the native incoming recording at full level.
    const auto move=search(cue+(drum ? 0. : beat),1.12*beat,.30*beat,begin,
        std::min(begin+int(repeat.size()),int(incoming.size())),
        [&](int i) {return std::pair{repeat[i-begin],incoming[i]};},
        [&](double t,double delta) {
            const double x=drum ? .5+(t-cue-delta)/(1.5*beat) : (t-cue-delta)/(2.*beat-delta);
            const double angle=std::lerp(share,1.,ease(x))*std::numbers::pi/2.;
            return std::pair{std::cos(angle),std::sin(angle)};
        },report.timingChecks);
    cue+=move.seconds;
    return move.improvement;
}
} // namespace limusic::layers::waveform
