// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_remix.h"

namespace limusic::layers {
// Keep a single pitched part on the other record's rhythm section. Both
// singers stay on their measured phrase boundaries throughout the swap.
struct MelodySwap {
    static bool clean(const Audio &dry, const Audio &voice, double at, bool gap) {
        const int count = int(dry.size()/reply::tick);
        if (voice.size()<dry.size() || at<.10 || at+.10>count*.01) return false;
        if (!gap && leadRms(voice,at-.4,at+.4)>.006) return false;
        const reply::Track singer(dry,voice,count);
        for (const auto &line : singer.lines)
            if (line.onset()<at && line.release()>at) return false;
        return singer.quiet(at-.045,at+.045,.055);
    }

    // Inspect the residual after removing voice, bass and drums. Compare
    // it with the host chords and separately with any exposed singer.
    template<class Friction>
    static double harmony(const Audio &src, const Parts &parts, const Audio &kit,
                          const Audio &host, const Parts &other, const Audio &rhythm,
                          double from, double to, double off, double on, bool outgoing, Friction friction) {
        const int start=int(from*rate), end=int(to*rate);
        if (start<0 || end>int(src.size()) || end<=start) return 0.;
        Audio melody(end-start), guide(end-start), singer(end-start);
        double tone=0, bed=0, drum=0, bass=0;
        for (int i=start; i<end; ++i) {
            const auto &s=src[i], &v=parts.voice[i], &b=parts.bass[i], &d=kit[i];
            const auto &r=host[i], &k=rhythm[i], &w=other.voice[i];
            const int j=i-start;
            melody[j]={s.left-v.left-b.left-d.left,s.right-v.right-b.right-d.right};
            guide[j]={r.left-k.left-w.left,r.right-k.right-w.right};
            if (outgoing ? i>=on*rate : i<off*rate) singer[j]=w;
            tone+=power(melody[j]);
            drum+=power(k);
            bass+=power(other.bass[i]);
            bed+=power(r);
        }
        const double n=end-start;
        if (tone<std::max(.00045*n,.045*bed) || tone>1.4*bed || drum<.00036*n || bass<.00010*n)
            return 0.;
        double shared=0, cost=0;
        int heard=0, windows=0;
        for (int i=rate/16; i<int(melody.size()); i+=rate/8) {
            ++windows;
            const double t=double(i)/rate;
            if (leadRms(melody,t-.0625,t+.0625)<.015) continue;
            const auto a=pitchAt(melody,i), b=pitchAt(guide,i);
            if (a.tonal<.22) continue;
            if (leadRms(singer,t-.0625,t+.0625)>.015 && friction(a,pitchAt(singer,i))>.22) return 0.;
            if (b.tonal<.22) continue;
            const double risk=friction(a,b);
            if (risk>.32) return 0.;
            for (int k=0; k<12; ++k) shared+=a.chroma[k]*b.chroma[k];
            cost+=risk;
            ++heard;
        }
        if (heard<2 || heard<.42*windows || cost>.085*heard || shared<.20*heard) return 0.;
        return .42*unit(shared/heard)+.33*heard/windows+.25*unit(1.-cost/(.10*heard));
    }

    template<class Friction>
    static bool plan(Exchange &swap, Remix &part, const Audio &a, const Audio &b,
                     const Parts &first, const Parts &second, const Audio &kitA, const Audio &kitB,
                     const Sustain &span, const Blend &p, const PairFit &pair, double center, double beat,
                     double off, double on, Friction friction) {
        if (!pair.canIsolate || pair.delayed || on<off || on-off>2.*beat) return false;
        part.outgoing = part.kind==Arrangement::OutgoingMelody;
        const int pivot=int(std::round(tempo::fraction(p,center)*p.beats));
        const auto at=[&](int n) {
            return !p.tempoRamp ? center+n*beat
                : center+tempo::beatTime(p,pivot+n)-tempo::beatTime(p,pivot);
        };
        int before=0, after=0;
        for (int n : {2,3,4,6,8,12}) {
            if (at(-n)>=span.start+.55*beat) before=n;
            if (at(n)<=span.finish-.55*beat) after=n;
        }
        if (!before || !after) return false;
        swap.drums=part.outgoing ? at(-before) : at(after);
        swap.music=part.outgoing ? at(after) : at(-before);
        // Give the incoming drop its whole kit on the first hit.
        if (!part.outgoing && p.dropAt>0.) swap.drums=at(-1);
        part.from=part.outgoing ? std::max(center+.03,off+.06) : swap.music+.42*beat;
        part.to=part.outgoing ? swap.music-.42*beat : std::min({center-.04,off-.06,swap.drums-.25*beat});
        if (part.to-part.from<1.25*beat) return false;
        const Timbre oldKit(a,kitA,first,swap.drums-2*beat,swap.drums);
        const Timbre newKit(b,kitB,second,swap.drums,swap.drums+2*beat);
        if (std::min(oldKit.kit,newKit.kit)<.016 || newKit.kit<.45*oldKit.kit) return false;
        const double match=oldKit.match(newKit);
        if (match<.54) return false;
        part.quality=part.outgoing ?
            harmony(a,first,kitA,b,second,kitB,part.from,part.to,off,on,true,friction) :
            harmony(b,second,kitB,a,first,kitA,part.from,part.to,off,on,false,friction);
        swap.affinity=.35*match+.25*pair.similarity+.40*part.quality;
        return part.quality>0 && swap.affinity>=.56;
    }

    static Envelope curve(const Exchange &swap, const Sustain &span, double t, double center, double beat,
                          double common, double vocalA, double vocalB) {
        const auto turn=[common](double u) {
            const double angle=std::numbers::pi/2*ease(u);
            const double x=u>=1. ? 0. : std::cos(angle), y=std::sin(angle);
            const double norm=1./std::sqrt(1.+2.*common*x*y);
            return std::array{x*norm,y*norm};
        };
        const auto kit=turn(1.+(t-swap.drums+.002)/(.22*beat));
        const auto melody=turn(.5+(t-swap.music)/(.80*beat));
        const auto sub=turn(1.+(t-center+.002)/.024);
        const double amount=ease((t-span.start)/beat)*ease((span.finish-t)/beat);
        return {{kit[0],melody[0],sub[0],vocalA},{kit[1],melody[1],sub[1],vocalB},amount};
    }

    static void compare(MixTrial &trial, const Remix &part, const Audio &host, const Audio &mix,
                        const Audio &best, double beat) {
        if (trial.veto) return;
        const int begin=int(part.from*rate), end=int(part.to*rate);
        const double low=std::min(part.leftEnergy,part.rightEnergy), high=std::max(part.leftEnergy,part.rightEnergy);
        if (low<std::max(.00045*part.samples,.063096*high) || trial.lockedRun<2.*beat) {
            trial.veto="buried melody";
            return;
        }
        double change=0., reference=0.;
        for (int j=begin; j<end; j+=rate/4) {
            double dry=0., output=0.;
            const int stop=std::min(j+rate/4,end);
            for (int i=j; i<stop; ++i) {
                dry+=power(host[i]);
                output+=power(mix[i]);
                reference+=power(best[i]);
                change+=power({mix[i].left-best[i].left,mix[i].right-best[i].right});
            }
            if (stop-j>=rate/8 && (output<.50*dry || output>2.*dry)) {
                trial.veto="melody level";
                return;
            }
        }
        if (change<.035*reference) trial.veto="indistinct melody";
        else trial.score-=.18*part.quality*unit(std::sqrt(low/high)/.6);
    }
};
} // namespace limusic::layers
