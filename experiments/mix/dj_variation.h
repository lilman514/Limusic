// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_reply.h"

namespace limusic::layers {
// Only compare cues on the original recordings. The render may have an
// unwarped pickup on A, an alternate entry on B or a shared tempo ramp.
inline int wordMatch(const Overlap &o, const Blend &p, int cue, double lock, double t, double u) {
    if (o.wordplay.empty() || p.duration <= lock) return 0;
    const auto source = [&](double at, double span, double prefix) {
        if (at >= p.duration) return span+at-p.duration;
        if (p.tempoRamp) return tempo::fraction(p,at)*span;
        if (at <= prefix) return at;
        return prefix+(at-prefix)*(span-prefix)/(p.duration-prefix);
    };
    const double x = o.outgoingOrigin+source(t,p.leftSpan,lock);
    const double y = double(cue)/rate+source(u,p.rightSpan,0.);
    for (const auto &link : o.wordplay)
        if (std::abs(link[0]-x)<=.18 && std::abs(link[1]-y)<=.18) return int(link[2]);
    return 0;
}

struct Variation {
    bool vocal = false, drums = false;
    Reply part;
    Audio insert;
    int start = 0;

    template<class Fit>
    bool prepare(int choice, const Audio &a, const Audio &b, const Audio &kit, const Parts &first,
                 const Parts &second, const Blend &p, double begin, double end, double center,
                 double beat, double off, double on, double lock, int cue, Overlap &o,
                 const PairFit &pair, Fit fit) {
        vocal = choice==0;
        drums = choice==2;
        if (vocal) {
            const auto words = [&](double x,double y) { return wordMatch(o,p,cue,lock,x,y); };
            part = findReply(a,b,first.voice,second.voice,p,begin,end,center,beat,off,on,words,
                             second.dryTail,&o.replyEvidence);
            if (!part.strength || part.to >= std::min(off,on)) return false;
            start = int(std::round(part.from*rate));
            const int src = int(std::round(part.source*rate)), n = int(std::round(part.to*rate))-start;
            if (src<0 || n<=0 || src+n>int(second.voice.size())) return false;
            insert.assign(second.voice.begin()+src,second.voice.begin()+src+n);
            return true;
        }
        if (pair.rhythm<.30 || pair.similarity<.35 || (!drums && pair.clash>.58) || beat>.58) return false;
        if (drums && (pair.similarity<.48 || pair.rhythm<.49)) return false;
        // Tease a half-phrase, then leave the original deck alone before
        // the exchange. Measure both lengths on the live beat clock.
        const auto at = [&](int beats) {
            return p.tempoRamp ? tempo::beatTime(p,std::round(tempo::fraction(p,center)*p.beats)+beats)
                               : center+beats*beat;
        };
        for (int beats : {4,2}) {
            if (p.tempoRamp && std::round(tempo::fraction(p,center)*p.beats)+beats>p.beats) continue;
            if (at(-2*beats)<begin || at(beats)>end || std::abs(at(0)-center)>.020) continue;
            const int src = int(std::round(at(0)*rate)), span = int(std::round(at(beats)*rate))-src;
            start = int(std::round(at(-2*beats)*rate));
            const int n = int(std::round(at(-beats)*rate))-start;
            if (src<0 || span<rate/2 || n<rate/2 || src+span>int(std::min({b.size(),kit.size(),
                second.voice.size(),second.bass.size()})) || start<0 || start+n>int(first.voice.size())) continue;
            Audio riff(span);
            double l=0, r=0, l2=0, r2=0, music=0, dry=0, vocals=0, active=0, bed=0;
            double strongest=0;
            std::array<double,8> accents{};
            for (int k=0; k<span; ++k) {
                const int i=src+k;
                const auto &v=second.voice[i], &d=kit[i], &s=second.bass[i];
                const double x=drums ? d.left : b[i].left-d.left-s.left-v.left;
                const double y=drums ? d.right : b[i].right-d.right-s.right-v.right;
                l+=.027*(x-l);
                r+=.027*(y-r);
                if (drums) {
                    l2+=.032*(x-l-l2);
                    r2+=.032*(y-r-r2);
                }
                riff[k]={float(x-l-l2),float(y-r-r2)};
                accents[2*beats*k/span]+=power(riff[k]);
                dry+=power(b[i]);
                music+=power(riff[k]);
                vocals+=power(v);
            }
            for (int i=start;i<start+n;++i) {
                active+=power(first.voice[i]);
                bed+=power(a[i]);
            }
            if (drums) {
                // Tease the next kit without borrowing its singer or doubling its sub.
                // A lone transient or a flat hiss cannot carry a rhythmic answer.
                if (music<std::max(.00038*span,.022*dry) || active>.32*bed) continue;
                for (double x : accents) strongest=std::max(strongest,x);
                if (strongest>.82*music || strongest*beats*2<1.22*music) continue;
            } else if (music<std::max(.00048*span,.06*dry) || vocals>.35*music || active>.10*bed) continue;
            // High-passed percussion carries less energy than a full instrumental.
            const double clarity=unit(std::sqrt(music/(dry+.01))/(drums?.24:.55));
            part={at(-2*beats),at(-beats),at(0),.38*clarity+.32*pair.similarity+.30*pair.rhythm,0};
            if (part.strength<.55) continue;
            insert=fit(riff,0,span,n,0,nullptr);
            return true;
        }
        return false;
    }

    template<class Friction>
    bool apply(const Audio &a, Audio &b, Friction friction) const {
        const int n=int(insert.size());
        if (start<0 || n<rate/5 || start+n>int(std::min(a.size(),b.size()))) return false;
        double backing=0, layer=0, existing=0, clash=0, correlation=0;
        int windows=0;
        for (int k=0;k<n;++k) {
            backing+=power(a[start+k]);
            existing+=power(b[start+k]);
            layer+=power(insert[k]);
            const auto &x=a[start+k], &y=b[start+k];
            correlation+=.5*((x.left+y.left)*insert[k].left+(x.right+y.right)*insert[k].right);
        }
        if (backing<.00065*n || layer<.00025*n || existing>(vocal?.85:.30)*backing) return false;
        if (std::abs(correlation)>.42*std::sqrt(layer*(backing+existing))) return false;
        const double target=vocal?.53:drums?.38:.44;
        const double gain=std::min(vocal?1.40:drums?2.0:1.32,target*std::sqrt(backing/layer));
        if (gain*gain*layer<.09*backing) return false;
        for (int k=rate/20;k<n;k+=rate/10) {
            const double f=friction(pitchAt(a,start+k),pitchAt(insert,k));
            if (f>.32) return false;
            clash+=f;
            ++windows;
        }
        if (clash>=(vocal?.120:.090)*windows) return false;
        const double edge=rate*(vocal?.040:drums?.005:.018);
        for (int k=0;k<n;++k) {
            auto &y=b[start+k];
            const float g=float(gain*ease(std::min(k,n-1-k)/edge));
            y.left+=g*insert[k].left;
            y.right+=g*insert[k].right;
        }
        return true;
    }

    void compare(MixTrial &trial, const MixTrial &parent, const Audio &render, const Audio &original) const {
        trial.method=vocal?"vocal_reply":drums?"drum_tease":"hook_tease";
        // The new part may precede the main scoring window. Check the actual
        // limited result against the unchanged parent there, including silence.
        double diff=0, ref=0, result=0;
        const int n=int(insert.size());
        for (int k=start;k<start+n;++k) {
            const auto &x=original[k], &y=render[k];
            diff+=power({x.left-y.left,x.right-y.right});
            ref+=power(x);
            result+=power(y);
        }
        if (!trial.veto && (diff<.055*ref || diff>.75*ref || result<.84*ref || result>1.58*ref ||
            trial.level>parent.level+.045 || trial.bass>parent.bass+.035 || trial.stress>parent.stress+.006 ||
            trial.total+.01<parent.total || trial.longest+.11<parent.longest)) trial.veto="insert balance";
        const double credit=(vocal?.17:drums?.085:.115)*part.strength+.008*part.wordplay;
        trial.score=trial.veto ? parent.score+2. : std::round((trial.score-credit)*1000.)/1000.;
    }

    void publish(Overlap &o, const char *base) const {
        o.baseMethod=base;
        o.replyFrom=part.from;
        o.replyTo=part.to;
        o.replySource=part.source;
        o.lyricLink=part.wordplay;
        o.audibleAt=std::min(o.audibleAt,part.from);
    }
};
} // namespace limusic::layers
