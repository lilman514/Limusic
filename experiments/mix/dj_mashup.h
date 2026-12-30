// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_remix.h"
#include "dj_stagger.h"
#include "dj_tune.h"
#include "dj_vocal_room.h"

namespace limusic::layers {
struct Harmony {
    struct Fit {
        double cost=0, worst=0, shared=0;
        int heard=0;
        double merit() const { return (shared-1.6*cost)/std::max(1,heard); }
        bool safe() const { return heard>=3 && worst<.38 && cost<.09*heard && shared>.25*heard; }
    };
    std::array<Fit,5> fits{};

    // The backing is the isolated accompaniment plus bass, without either
    // singer or the kit. Compare simultaneous notes, not a global key tag.
    template<class Friction>
    Harmony(const Audio &bed,const Audio &vocal,Friction friction) {
        for (int i=rate/16;i<int(bed.size());i+=rate/8) {
            const auto a=pitchAt(bed,i), b=pitchAt(vocal,int(i*double(vocal.size())/bed.size()));
            if (std::min(a.tonal,b.tonal)<.22) continue;
            for (int shift=-2;shift<=2;++shift) {
                auto v=b;
                auto &m=fits[shift+2];
                for (int k=0;k<12;++k) {
                    v.chroma[k]=b.chroma[(k+12-shift)%12];
                    m.shared+=a.chroma[k]*v.chroma[k];
                }
                const double x=friction(a,v);
                m.worst=std::max(m.worst,x);
                m.cost+=x;
                ++m.heard;
            }
        }
    }
    int best() const {
        int chosen=0;
        double score=fits[2].merit()+.085;
        for (int n:{-1,1,-2,2}) {
            const auto &f=fits[n+2];
            const double value=f.merit()-.025*std::abs(n);
            if (f.safe() && value>score) { score=value; chosen=n; }
        }
        return chosen;
    }
};

// Work on decks already fitted to the same beat clock. A whole phrase may
// change key in the rests on either side, never in the middle of a word.
struct Mashup {
    Stagger stage{};
    double from=0, to=0, quality=0, source=0;
    int shift=0, firstFrame=0;
    double sungPower=0;
    bool outgoing=false;
    Audio isolated;

    template<class Friction>
    void plan(const std::vector<Stagger> &stages,const Audio &a,const Audio &b,
              const Audio &kitA,const Audio &kitB,const Parts &first,const Parts &second,
              const Blend &p,double center,double beat,double off,double on,
              int budgetMs,Friction friction) {
        if (stages.empty() || budgetMs<250 || off<0 || on<0 || beat<=0 || p.beats<8) return;
        const int count=int(std::min({a.size(),b.size(),kitA.size(),kitB.size(),
            first.voice.size(),second.voice.size(),first.bass.size(),second.bass.size()})/reply::tick);
        if (count<100) return;
        QElapsedTimer timer;
        timer.start();
        const reply::Track left(a,first.voice,count), right(b,second.voice,count);
        constexpr double pad=.065;
        for (bool old:{true,false}) {
            const auto &singer=old ? left : right;
            const auto &voice=old ? first.voice : second.voice;
            const auto &other=old ? second : first;
            const auto &own=old ? first : second;
            const auto &dry=old ? b : a;
            const auto &kit=old ? kitB : kitA;
            for (const auto &line:singer.lines) {
                const double x=line.onset(), y=line.release();
                if (!line.clear() || line.duration()<std::max(.48,1.5*beat) ||
                    line.level<.022 || line.presence<.22 || line.density<.60 ||
                    !singer.quiet(x-pad,x,line.level) || !singer.quiet(y,y+pad,line.level)) continue;
                if (old && (y+pad>std::min(off,on) || y<center+beat)) continue;
                if (!old && (x+pad>=on || x>center-beat)) continue;
                // Only borrow material from a muted intro. A displaced phrase
                // must finish before the normal vocal gate on both clocks.
                for (int steps:{0,-4,-8,4}) {
                    if (steps && (old || y+.15>on)) continue;
                    const auto move=[&](double t) {
                        if (!steps) return t;
                        if (!p.tempoRamp) return t+steps*beat;
                        return tempo::beatTime(p,tempo::fraction(p,t)*p.beats+steps);
                    };
                    const double start=move(x), end=move(y);
                    if (steps && end+.15>on) continue;
                    if (start-pad<0 || end+pad>count*.01 || end-start<1.45*beat) continue;
                    if (!old && start-pad<off+.065 &&
                        !left.quiet(start-pad,std::min(off+.065,end+pad),line.level)) continue;
                    if (!old && end+pad<on && !right.quiet(on-.04,on+.04,line.level)) continue;
                    const Stagger *choice=nullptr;
                    for (const auto &s:stages) {
                        if (s.method.beats<8 || start-pad<s.span.start || end+pad>s.span.finish) continue;
                        if (old ? start<s.swap.music+.4*beat : end>s.swap.music-.4*beat) continue;
                        if (!choice || choice->method.beats<s.method.beats) choice=&s;
                    }
                    if (!choice || timer.elapsed()>=budgetMs) continue;
                    const int begin=int(std::lround((start-pad)*rate)), frames=int(std::lround((end-start+2*pad)*rate));
                    const int orig=int(std::lround((x-pad)*rate)), size=int(std::lround((y-x+2*pad)*rate));
                    if (orig<0 || orig+size>count*reply::tick || begin<0 || begin+frames>count*reply::tick ||
                        frames<.94*size || frames>1.06*size) continue;
                    Audio phrase(voice.begin()+orig,voice.begin()+orig+size), bed(frames);
                    double level=0;
                    for (int k=0;k<frames;++k) {
                        const int i=begin+k;
                        const auto &v=other.voice[i];
                        const auto &base=other.bass[i], &borrow=own.bass[i];
                        const double pivot=ease(1.+(double(i)/rate-center+.002)/.024);
                        const double sub=(old ? 1.-pivot : pivot)*std::numbers::pi/2;
                        const float kept=float(std::cos(sub)-1.), added=float(std::sin(sub));
                        bed[k]={dry[i].left-v.left-kit[i].left+kept*base.left+added*borrow.left,
                                dry[i].right-v.right-kit[i].right+kept*base.right+added*borrow.right};
                        level+=power(bed[k]);
                    }
                    const double rms=std::sqrt(level/frames);
                    if (rms<.021 || line.level<.19*rms || line.level>2.7*rms) continue;
                    const Harmony probe(bed,phrase,friction);
                    const int n=probe.best();
                    if (!probe.fits[n+2].safe()) continue;
                    auto result=tune::shift(phrase,n,frames,budgetMs-int(timer.elapsed()));
                    if (result.empty()) continue;
                    const auto verified=(!n && frames==size) ? probe.fits[2] : Harmony(bed,result,friction).fits[2];
                    if (!verified.safe() || (n && verified.merit()<probe.fits[2].merit()+.055)) continue;
                    const auto room=vocalRoom(result,bed);
                    if (room.crowded()) continue;
                    const double fit=.43*unit(verified.merit())+.29*line.density-.15*room.loss+
                        .28*unit((end-start)/(4*beat))-.025*std::abs(n)-(steps?.035:0.);
                    if (fit<=quality) continue;
                    stage=*choice;
                    stage.method.name="live_remix";
                    stage.method.arrangement=Arrangement::Vocal;
                    outgoing=old;
                    source=x;
                    from=start;
                    to=end;
                    firstFrame=begin;
                    shift=n;
                    quality=fit;
                    isolated=std::move(result);
                }
            }
        }
    }

    void apply(Envelope &g,double t,double beat) const {
        // Open space over a beat. The normal bass handoff keeps ownership
        // of the sub. Only the singer is left on its own deck in the phrase.
        const double edge=std::min(.90*beat,.48*(to-from));
        const double attack=std::min(edge,from-stage.span.start);
        const double release=std::min(edge,stage.span.finish-to);
        const double open=ease(1.+(t-from)/attack)*ease(1.+(to-t)/release);
        auto &singer=outgoing ? g.left : g.right;
        auto &bed=outgoing ? g.right : g.left;
        singer.tone*=1.-open;
        bed.tone=std::lerp(bed.tone,1.,open);
        singer.rhythm*=1.-.90*open;
        bed.rhythm=std::lerp(bed.rhythm,1.,open);
        const double vocal=ease(1.+(t-from)/.060)*ease(1.+(to-t)/.060);
        singer.lead=std::lerp(singer.lead,1.,vocal);
        bed.lead*=1.-vocal;
    }

    void replace(int i,Stereo &deck,Stereo dry,double gain) const {
        const int k=i-firstFrame;
        if (k<0 || k>=int(isolated.size())) return;
        const double edge=std::min(k,int(isolated.size())-1-k)/(.03*rate);
        // Channel::stems already subtracted the original from the residual.
        // Replace just its lead contribution, with a seam inside the rest.
        const double amount=gain*(source==from ? ease(edge) : 1.);
        deck.left+=float(amount*(isolated[k].left-dry.left));
        deck.right+=float(amount*(isolated[k].right-dry.right));
    }

    void measure(int i,double deckGain) {
        const int k=i-firstFrame;
        if (k>=0 && k<int(isolated.size()) && i>=from*rate && i<to*rate)
            sungPower+=2.*power(isolated[k])*deckGain*deckGain;
    }

    void compare(MixTrial &trial,const Remix &remix) const {
        if (trial.veto) return;
        const double a=std::sqrt(sungPower/std::max(1,remix.samples));
        const double b=std::sqrt((outgoing ? remix.rightEnergy : remix.leftEnergy)/std::max(1,remix.samples));
        if (std::min(a,b)<std::max(.016,.22*std::max(a,b))) trial.veto="buried mashup";
        else trial.score-=.32*quality*unit(std::min(a,b)/(.50*std::max(a,b)));
    }
};
} // namespace limusic::layers
