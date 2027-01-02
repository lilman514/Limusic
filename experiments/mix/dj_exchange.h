// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_sustain.h"
#include "dj_tempo.h"

namespace limusic::layers {
// Measure the kit and the backing left after removing drums, bass and
// voice. Use half-beat accents and spectral balance of the actual stems.
struct Timbre {
    std::array<double,8> accents{};
    std::array<double,3> bands{};
    double kit=0, bed=0;
    Timbre(const Audio &dry, const Audio &drums, const Parts &parts, double from, double to) {
        const int begin = std::max(0,int(from*rate)), end = std::min(int(dry.size()),int(to*rate));
        double low=0, mid=0;
        for (int i=begin; i<end; ++i) {
            const auto d=drums[i], v=parts.voice[i], b=parts.bass[i];
            const double x=.5*(d.left+d.right);
            low+=.024*(x-low);
            mid+=.21*(x-mid);
            bands[0]+=low*low;
            bands[1]+=(mid-low)*(mid-low);
            bands[2]+=(x-mid)*(x-mid);
            bed+=power({dry[i].left-v.left-b.left-d.left,dry[i].right-v.right-b.right-d.right});
            const double hit=power(d);
            kit+=hit;
            accents[8*(i-begin)/(end-begin)]+=hit;
        }
        kit=std::sqrt(kit/std::max(1,end-begin));
        bed=std::sqrt(bed/std::max(1,end-begin));
    }

    double match(const Timbre &other) const {
        const auto similarity=[](const auto &x,const auto &y) {
            double xx=0, yy=0, xy=0;
            for (size_t i=0;i<x.size();++i) {
                xx+=x[i]; yy+=y[i]; xy+=std::sqrt(x[i]*y[i]);
            }
            return unit(xy/std::sqrt(1.e-12+xx*yy));
        };
        return .55*similarity(accents,other.accents)+.45*similarity(bands,other.bands);
    }
};

// Boost a quiet deck only while it owns a featured part. A bed of
// residual sound must not be lifted back over the handoff.
inline double exchangeSupport(const Envelope &g) {
    const auto featured=[](const Gains &f) { return std::max({f.rhythm,f.tone,f.bass,f.lead}); };
    return ease((std::min(featured(g.left),featured(g.right))-.55)/.35);
}

struct Exchange {
    double drums=-1, music=-1, affinity=0;
    double kitSupport=.68, musicSupport=-1.;
    bool carryBacking=false;
    bool plan(const Audio &a, const Audio &b, const Audio &kitA, const Audio &kitB,
              const Parts &left, const Parts &right, const Sustain &span,
              const PairFit &pair, const Blend &p, double center, double beat) {
        if (!pair.canIsolate || pair.similarity<.38 || pair.clash>.62 || pair.delayed) return false;
        const int pivot=int(std::round(tempo::fraction(p,center)*p.beats));
        const auto position=[&](int n) {
            return p.tempoRamp ? tempo::beatTime(p,pivot+n) : center+n*beat;
        };
        const int lead = center-span.start>=10*beat ? 8 : center-span.start>=5*beat ? 4 : 2;
        const int tail = span.finish-center>=5*beat ? 4 : 2;
        if (position(-lead)<span.start+.3*beat || position(tail)>span.finish-.3*beat) return false;
        const Timbre outgoing(a,kitA,left,position(-4),center), incoming(b,kitB,right,center,position(4));
        const Timbre pickup(b,kitB,right,position(-lead),center), release(a,kitA,left,center,position(tail));
        if (std::min(outgoing.kit,incoming.kit)<.018 || std::min(outgoing.bed,incoming.bed)<.014) return false;
        affinity = .65*outgoing.match(incoming)+.35*pair.similarity;
        if (affinity<.65) return false;
        // Trade the drums first if there is a kit to bring in and a riff
        // to keep. Otherwise preview the new riff over the outgoing beat.
        const double percussion = std::min(pickup.kit/incoming.kit,release.bed/outgoing.bed);
        const double backing = std::min(pickup.bed/incoming.bed,release.kit/outgoing.kit);
        if (std::max(percussion,backing)<.42) return false;
        const bool kitFirst = percussion>=.55 && percussion+.20>=backing;
        drums = kitFirst ? position(-lead) : position(tail);
        music = kitFirst ? position(tail) : position(-lead);
        return true;
    }

    Envelope curve(const Sustain &span, double t, double center, double beat, double common,
                   double vocalA, double vocalB, bool singleKit=false) const {
        const auto stage=[common](double u, double v) {
            const double norm=1./std::sqrt(std::max(1.,u*u+v*v+2.*common*u*v));
            return std::array{u*norm,v*norm};
        };
        const double in=ease((t-span.start)/beat), out=ease((span.finish-t)/beat);
        const double width=carryBacking ? 1.5 : .55;
        const double tone=ease(.5+(t-music)/(width*beat));
        const double low=ease(1.+(t-center+.002)/.024)*std::numbers::pi/2;
        const double pad=musicSupport<0. ? .09+.33*span.color : musicSupport;
        const auto kit=[&] {
            if (singleKit) {
                // Finish the equal-power handoff ahead of the hit, inside the 0.28-beat gate margin.
                const double finish=drums-std::min(.040,.13*beat);
                if (t>=finish) return std::array{0.,1.};
                const double angle=ease(1.+(t-finish)/(.15*beat))*std::numbers::pi/2.;
                return stage(std::cos(angle),std::sin(angle));
            }
            const double rhythm=ease(.5+(t-drums)/(.50*beat));
            return stage(std::lerp(1.,kitSupport*out,rhythm),std::lerp(kitSupport*in,1.,rhythm));
        }();
        const auto bed=stage(std::lerp(1.,pad*out,tone),std::lerp(pad*in,1.,tone));
        const auto sub=stage(std::cos(low),std::sin(low));
        const auto voice=stage(vocalA,vocalB);
        return {{kit[0],bed[0],sub[0],voice[0]}, {kit[1],bed[1],sub[1],voice[1]}, in*out};
    }
};
} // namespace limusic::layers
