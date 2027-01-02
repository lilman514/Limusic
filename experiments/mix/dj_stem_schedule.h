// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_balance.h"
#include "dj_exchange.h"

namespace limusic::layers::schedule {
// Use the same crossover as playback. A bass-heavy kick must not make
// the incoming upper kit look stronger than it will sound after the swap.
struct Source {
    const Audio &audio, &drums;
    const Parts &parts;
    Channel left{0.,0.,true}, right{0.,0.,true};
    std::array<Stereo,2> sample(int i) {
        const auto x=audio[i], d=drums[i], v=parts.voice[i], b=parts.bass[i];
        constexpr Gains rhythm{1.,0.,0.,0.};
        const Stereo kit{float(left.stems(x.left,d.left,v.left,b.left,rhythm)),
                         float(right.stems(x.right,d.right,v.right,b.right,rhythm))};
        const Stereo bed{float(x.left-d.left-v.left-b.left-left.bass),
                         float(x.right-d.right-v.right-b.right-right.bass)};
        return {kit,bed};
    }
};

struct Power {
    double a=0., b=0., cross=0.;
    void add(Stereo x,Stereo y) {
        a+=power(x);
        b+=power(y);
        cross+=x.left*y.left+x.right*y.right;
    }
    double sum(double x,double y) const {
        return std::max(0.,x*x*a+y*y*b+x*y*cross);
    }
};

struct Profile {
    struct Slice {
        Power kit, bed, voice;
        double time=0., floor=0.;
    };
    static constexpr int reach=12;
    std::array<Slice,2*reach*4> bins{};
    int count=0;

    template<class Clock>
    Profile(Source a,Source b,int before,int after,Clock at) {
        const int limit=int(std::min(a.audio.size(),b.audio.size()));
        const auto frame=[&](double t) {return std::clamp(int(std::round(t*rate)),0,limit);};
        const int start=frame(at(-before));
        for (int i=std::max(0,start-rate/30);i<start;++i) { a.sample(i); b.sample(i); }
        for (int n=-before;n<after;++n) {
            const double t=at(n), step=(at(n+1)-t)/4.;
            for (int k=0;k<4;++k) {
                const int begin=frame(t+k*step), end=frame(t+(k+1)*step);
                if (end<=begin) continue;
                auto &s=bins[count++];
                s.time=t+(k+.5)*step;
                s.floor=.010*.010*(end-begin);
                for (int i=begin;i<end;++i) {
                    const auto x=a.sample(i), y=b.sample(i);
                    s.kit.add(x[0],y[0]);
                    s.bed.add(x[1],y[1]);
                    s.voice.add(a.parts.voice[i],b.parts.voice[i]);
                }
            }
        }
    }

    // A vocal can carry the other deck through the drum handoff. Count
    // only sustained lead over audible backing, within the two vocal gates.
    double leadSupport(const Exchange &swap,const Sustain &span,double center,double beat,
                       double common,double leave,double enter) const {
        const bool outgoing=swap.music<center;
        double heard=0., overlap=0.;
        int shared=0, longest=0, run=0;
        for (int i=0;i<count;++i) {
            const auto &s=bins[i];
            if (s.time<span.start || s.time>span.finish) continue;
            const auto g=swap.curve(span,s.time,center,beat,common,0.,0.,true);
            const double voice=outgoing ? s.voice.a : s.voice.b;
            const bool exposed=outgoing ? s.time<leave-.05 : s.time>enter+.05;
            const double backing=outgoing ? s.bed.b*g.right.tone*g.right.tone
                                          : s.bed.a*g.left.tone*g.left.tone;
            const double host=outgoing ? s.bed.a+s.kit.a : s.bed.b+s.kit.b;
            const double other=outgoing ? s.voice.b : s.voice.a;
            const double rival=outgoing ? s.bed.a*g.left.tone*g.left.tone
                                        : s.bed.b*g.right.tone*g.right.tone;
            const double floor=s.floor*3.;
            if (!exposed || voice<std::max(floor,.055*host) || backing<std::max(floor,.08*voice) ||
                backing>14.*voice || backing<.12*other || rival>2.5*backing) {
                run=0;
                continue;
            }
            ++shared;
            longest=std::max(longest,++run);
            const double fit=2.*std::sqrt(voice*backing)/(voice+backing);
            heard+=fit;
            if (std::abs(s.time-center)<1.5*beat) overlap+=fit;
        }
        if (shared<8 || longest<4 || overlap<2.) return 0.;
        return (heard+.75*overlap)/4.;
    }

    // Penalize losing a part, a hole or a surge in the combined backing,
    // and excess doubling of a busy riff. Common rests need no extra fill.
    double cost(const Exchange &swap,const Sustain &span,double center,double beat,double common) const {
        double sum=0., worst=0., last=0.;
        int heard=0;
        for (int i=0;i<count;++i) {
            const auto &s=bins[i];
            if (s.time<span.start || s.time>span.finish) continue;
            const auto g=swap.curve(span,s.time,center,beat,common,0.,0.,true);
            const double kit=s.kit.sum(g.left.rhythm,g.right.rhythm);
            const double music=s.bed.sum(g.left.tone,g.right.tone);
            const double ref=std::max(s.kit.a+s.bed.a,s.kit.b+s.bed.b);
            const double total=kit+music;
            const double delta=(total-ref)/(total+ref+s.floor);
            const double lostKit=std::max(0.,.45*std::max(s.kit.a,s.kit.b)-kit);
            const double lostBed=std::max(0.,.45*std::max(s.bed.a,s.bed.b)-music);
            const double competing=std::min(s.bed.a*g.left.tone*g.left.tone,s.bed.b*g.right.tone*g.right.tone);
            const double crowd=std::max(0.,competing-.10*ref);
            const double step=heard ? delta-last : 0.;
            const double loss=delta*delta+.20*step*step+(lostKit+lostBed+crowd)/(ref+s.floor);
            last=delta;
            sum+=loss;
            worst=std::max(worst,loss);
            ++heard;
        }
        return .75*sum/std::max(1,heard)+.25*worst;
    }
};
} // namespace limusic::layers::schedule
