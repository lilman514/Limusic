// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_exchange.h"
#include "dj_lead.h"
#include "dj_variation.h"

namespace limusic::layers {
// Each alternative uses the same fitted decks. A vocal or drum heard early
// stays on its own clock, so the next phrase doesn't repeat on takeover.
struct Remix {
    Arrangement kind=Arrangement::Standard;
    double from=-1, to=-1, quality=0, backingSwap=0, revealEnd=0;
    Variation pickup;
    bool outgoing=false;
    double leftEnergy=0, rightEnergy=0;
    int samples=0;

    void measure(int frame, double a, double b) {
        if (kind==Arrangement::Standard || frame<from*rate || frame>=to*rate) return;
        leftEnergy+=a;
        rightEnergy+=b;
        ++samples;
    }

    static double upperKit(const Audio &kit, double begin, double end) {
        const int first=std::max(0,int(begin*rate)), last=std::min(int(kit.size()),int(end*rate));
        double l=0, r=0, sum=0;
        for (int i=first;i<last;++i) {
            const auto &s=kit[i];
            l+=.017*(s.left-l);
            r+=.017*(s.right-r);
            sum+=(s.left-l)*(s.left-l)+(s.right-r)*(s.right-r);
        }
        return std::sqrt(sum/(2*std::max(1,last-first)));
    }

    bool relay(const Audio &kitA, const Audio &kitB, const Blend &p, const Sustain &span,
               const Exchange &swap, double center, double beat) {
        from=to=-1.;
        quality=0.;
        const double pivot=std::min(swap.drums,center);
        const int k=int(std::round(tempo::fraction(p,pivot)*p.beats));
        const auto at=[&](int n) {
            return p.tempoRamp ? tempo::beatTime(p,k+n) : pivot+n*beat;
        };
        for (int bars : {4,2}) {
            if (k<2*bars || at(-2*bars)<span.start-.11 || at(-bars)<span.start+beat) continue;
            const double x=std::max(span.start,at(-2*bars)), y=at(-bars);
            const double preview=upperKit(kitB,x,y), answer=upperKit(kitA,y,pivot);
            const double bed=upperKit(kitA,x,y), take=upperKit(kitB,center,center+2*beat);
            if (preview<std::max(.016,.35*bed) || answer<std::max(.017,.35*take) ||
                take<.016 || preview>2.2*std::max(.02,bed)) continue;
            int accents=0;
            for (int n=-2*bars;n<-bars;++n) {
                const double low=upperKit(kitB,at(n)+.16*beat,at(n)+.44*beat);
                const double high=upperKit(kitB,at(n),at(n)+.16*beat);
                accents+=high>std::max(.015,1.17*low);
            }
            if (accents*2<bars) continue;
            from=x;
            to=y;
            quality=.5*unit(preview/(.01+bed))+.5*accents/bars;
            return true;
        }
        return false;
    }

    // A sparse breakdown may have no upper drums to expose yet. Borrow
    // the next accented pattern and restore A before the final kit swap.
    template<class Fit>
    bool upcoming(const Audio &a, const Audio &b, const Parts &first, const Parts &second,
                  const Audio &kit, const Sustain &span, const Exchange &swap,
                  const Blend &p, double center, double beat, const PairFit &pair, Fit fit) {
        if (swap.drums<center) return false;
        Overlap unused;
        if (!pickup.prepare(2,a,b,kit,first,second,p,span.start,span.finish,
                            center,beat,0.,0.,0.,0,unused,pair,fit)) return false;
        from=pickup.part.from;
        to=pickup.part.to;
        quality=pickup.part.strength;
        return true;
    }

    template<class Friction>
    static double match(const Audio &a, const Parts &first, const Audio &kitA, const Audio &singing,
                        double x, double y, double beat, double density, Friction friction) {
        const auto frames=std::min({a.size(),first.voice.size(),first.bass.size(),kitA.size(),singing.size()});
        const int begin=int(x*rate), end=int(y*rate);
        if (begin<0 || end<=begin || end>int(frames)) return 0.;
        Audio backing(end-begin), voice(end-begin);
        double powerA=0, powerB=0;
        for (int i=begin;i<end;++i) {
            const auto &d=kitA[i], &v=first.voice[i], &l=first.bass[i];
            auto &s=backing[i-begin];
            s={a[i].left-v.left-l.left-d.left,a[i].right-v.right-l.right-d.right};
            voice[i-begin]=singing[i];
            powerA+=power(s);
            powerB+=power(voice[i-begin]);
        }
        if (powerA<.00055*backing.size() || powerB<.035*powerA || powerB>5*powerA) return 0.;
        double worst=0, clash=0, shared=0;
        int heard=0;
        for (int i=rate/16;i<int(voice.size());i+=rate/8) {
            const auto left=pitchAt(backing,i), right=pitchAt(voice,i);
            if (std::min(left.tonal,right.tonal)<.22) continue;
            const double cost=friction(left,right);
            worst=std::max(worst,cost);
            clash+=cost;
            for (int k=0;k<12;++k) shared+=left.chroma[k]*right.chroma[k];
            ++heard;
        }
        if (heard<2 || worst>.35 || clash>.085*heard || shared<.20*heard) return 0.;
        return .45*density+.35*unit(shared/heard)+.20*unit((y-x)/(4*beat));
    }

    // Keep the outgoing singer intact over a phrase of the next backing.
    // The full backing change still follows on its own downbeat.
    template<class Friction>
    bool carry(const Audio &a, const Audio &b, const Parts &first, const Parts &second,
               const Audio &kitB, const Sustain &span, const Blend &p, double center, double music,
               double off, double on, double beat, Friction friction) {
        const int count=int(std::min(a.size(),first.voice.size())/reply::tick);
        if (count<100) return false;
        const reply::Track singer(a,first.voice,count);
        const int k=int(std::round(tempo::fraction(p,center)*p.beats));
        const auto at=[&](int n) { return p.tempoRamp ? tempo::beatTime(p,k+n) : center+n*beat; };
        for (int n=0;n>=-12;n-=2) {
            const double y=at(n);
            if (y>std::min({on-.25,off-.06,music,span.finish})+.0001) continue;
            if (y<span.start+1.9*beat) break;
            for (int beats : {4,2}) {
                double x=at(n-beats);
                if (x<span.start-.11 || x<0 || k+n<beats) continue;
                x=std::max(x,span.start);
                int sung=0;
                const int lo=int(x*100), hi=int(y*100);
                if (hi>count || hi<=lo) continue;
                for (int i=lo;i<hi;++i) {
                    const auto &f=singer.frames[i];
                    sung+=f.ratio>=1. && f.voice>=std::max(.018,.20*f.dry);
                }
                const double density=double(sung)/(hi-lo);
                if (density<.62) continue;
                const double fit=match(b,second,kitB,first.voice,x,y,beat,density,friction);
                if (fit<=quality) continue;
                from=x;
                to=y;
                backingSwap=music;
                quality=fit;
                outgoing=true;
            }
        }
        return outgoing;
    }

    template<class Friction>
    bool vocal(const Audio &a, const Audio &b, const Parts &first, const Parts &second,
               const Audio &kitA, const Sustain &span, double music, double off,
               double on, double beat, Friction friction) {
        from=to=-1.;
        quality=0.;
        const auto frames=std::min({a.size(),b.size(),first.voice.size(),second.voice.size(),
                                    first.bass.size(),kitA.size()});
        const int count=int(frames/reply::tick);
        if (count<100 || on<span.start+2*beat) return false;
        const reply::Track singer(b,second.voice,count,second.dryTail);
        const reply::Track original(a,first.voice,count);
        constexpr double pad=.06;
        for (const auto &line:singer.lines) {
            const double x=line.onset(), y=line.release();
            const bool continues=y>on+pad && on+pad<span.finish;
            if (x-pad<span.start || x+beat>on || (!continues && y+pad>span.finish) ||
                !line.clear() || line.duration()<std::max(.45,1.5*beat) ||
                line.presence<.23 || line.density<.62 || line.level<.023 ||
                std::min(y,music)-x<1.5*beat) continue;
            if (!singer.quiet(x-pad,x,line.level) || (!continues && !singer.quiet(y,y+pad,line.level))) continue;
            // Never silence a returning lyric on the first record.
            if (x-pad<off+.06 && !original.quiet(x-pad,std::min(off+.06,y+pad),line.level)) continue;
            if (y+pad<on && !singer.quiet(on-.035,on+.035,line.level)) continue;

            const double fit=match(a,first,kitA,second.voice,x,std::min(y,music),beat,line.density,friction);
            if (fit<=quality) continue;
            from=x;
            to=std::min(y,music);
            revealEnd=continues ? std::min(y,on+.26) : y;
            backingSwap=music;
            quality=fit;
        }
        return from>=0.;
    }

    void apply(Envelope &g, double t, double beat, double common) const {
        if (kind==Arrangement::Standard) return;
        if (kind==Arrangement::Vocal) {
            if (outgoing) {
                const double edge=.5*beat;
                const double open=ease((t-from)/edge);
                const double close=backingSwap-to<.25*beat ? ease((to+edge-t)/edge) : ease((to-t)/edge);
                const double u=std::lerp(g.left.tone,.22,open*close);
                const double v=std::lerp(g.right.tone,1.,open*close);
                const double norm=1./std::sqrt(std::max(1.,u*u+v*v+2.*common*u*v));
                g.left.tone=u*norm;
                g.right.tone=v*norm;
                return;
            }
            const double reveal=ease(1.+(t-from)/.06)*ease(1.+(revealEnd-t)/.06);
            g.right.lead=std::max(g.right.lead,reveal);
            // Give the exposed vocal room above the outgoing chords.
            g.right.tone*=1.-.65*reveal*ease((backingSwap-t)/beat);
            return;
        }
        const double edge=std::min(.13,.38*beat);
        const double entry=ease((t-from)/edge), leave=ease((t-to+edge)/edge);
        const double giveBack=ease((t-to+edge)/edge)*ease((to+1.4*beat-t)/(.5*beat));
        const double change=entry*(1.-leave);
        const bool lifted=!pickup.insert.empty();
        const double u=std::lerp(g.left.rhythm,lifted?.78:.38,change)+.13*giveBack;
        const double v=std::lerp(g.right.rhythm,lifted?.10:1.,change)*(1.-.78*giveBack);
        const double norm=1./std::sqrt(std::max(1.,u*u+v*v+2.*common*u*v));
        g.left.rhythm=u*norm;
        g.right.rhythm=v*norm;
    }

    void compare(MixTrial &trial, const MixTrial &compact,
                 const Audio &mix, Audio &reference) const {
        constexpr int step=8;
        if (kind==Arrangement::Standard) {
            reference.reserve(mix.size()/step+1);
            for (size_t i=0;i<mix.size();i+=step) reference.push_back(mix[i]);
            return;
        }
        if (trial.veto) return;
        if (from<0 || to<=from || to*rate>mix.size() || reference.size()<(mix.size()+step-1)/step) { trial.veto="missing reference"; return; }
        double change=0, base=0, result=0;
        for (int k=int(from*rate)/step;k<int(to*rate)/step;++k) {
            const auto &u=reference[k], &v=mix[k*step];
            change+=power({u.left-v.left,u.right-v.right});
            base+=power(u);
            result+=power(v);
        }
        const double x=std::sqrt(leftEnergy/(2*std::max(1,samples)));
        const double y=std::sqrt(rightEnergy/(2*std::max(1,samples)));
        if (change<.035*base || std::min(x,y)<std::max(.015,.25119*std::max(x,y)))
            trial.veto="buried part";
        else if (result<.81*base || result>1.60*base || change>.85*base) trial.veto="remix level";
        else if (trial.level>compact.level+.06 || trial.bass>compact.bass+.08 ||
                 trial.stress>compact.stress+.018) trial.veto="remix balance";
        else {
            // Reward only phrases that survived the actual stem gains.
            const double balance=unit(std::min(x,y)/std::max(x,y)/.6);
            trial.score-=quality*balance*(kind==Arrangement::Vocal ? .14 : .065);
        }
    }

    void publish(Overlap &o) const {
        o.remixOutgoing=outgoing;
        const bool phrase = kind==Arrangement::Vocal || kind==Arrangement::OutgoingMelody ||
                            kind==Arrangement::IncomingMelody;
        o.remixFrom=phrase ? from : -1.;
        o.remixTo=phrase ? to : -1.;
        o.previewFrom=kind==Arrangement::Percussion ? from : -1.;
        o.previewTo=kind==Arrangement::Percussion ? to : -1.;
    }
};
} // namespace limusic::layers
