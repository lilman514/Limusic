// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_stagger.h"
#include "dj_balance.h"

namespace limusic::layers {
// Describe the two sections we actually have, rather than trusting a
// playlist genre or classifying every fast track as a hard dance record.
enum class Texture { Vocal, Impact, Groove, Melodic, Broken, Mixed };

inline Texture texture(const PairFit &f,const Blend &p,const Edge &a,const Edge &b) {
    if (f.phrase>.45 || f.voiceAtCut>.73) return Texture::Vocal;
    if (p.dropAt>0. || (p.bpm>=145 && f.bass>.53 && f.rhythm>.65 && p.houseGroove))
        return Texture::Impact;
    if ((a.melodic || b.melodic || f.harmony>.60) && f.rhythm<.76) return Texture::Melodic;
    if (p.houseGroove) return Texture::Groove;
    if (f.rhythm>.60 && f.similarity>.53 && a.drums.size()>8 && b.drums.size()>8)
        return Texture::Broken;
    return Texture::Mixed;
}

inline double preference(Texture shape,const MixTrial &t,const PairFit &f,double beat,
                         bool hybrid,bool trade,bool kit) {
    if (t.veto || t.lockedRun<2*beat) return 0.;
    const double heard=unit(t.lockedRun/(8*beat));
    switch (shape) {
    case Texture::Vocal: return hybrid ? .32*heard : 0.;
    case Texture::Impact: return .19*heard*unit(1.-t.bass/.14)*(kit ? .45 : 1.);
    case Texture::Groove: return .23*unit(t.lockedRun/(16*beat))*f.similarity;
    case Texture::Melodic: return .18*heard*(kit ? 1. : f.harmony)*(1.-f.clash);
    case Texture::Broken: return .19*heard*f.similarity*(trade ? 1. : .55);
    default: return 0.;
    }
}

struct Trade {
    Stagger stage{};
    bool drums=false;
    double from=0, back=0, end=0, quality=0, edge=0;
    struct Contribution { double a=0,b=0; };
    std::vector<Contribution> energy;
    Contribution call, answer;
    double callTotal=0, answerTotal=0;
    static constexpr int stride=rate/1000;

    // Preview one incoming part, let the outgoing one answer for an equal
    // number of beats, then let the original staged plan finish the change.
    void plan(const std::vector<Stagger> &options,const Audio &a,const Audio &b,
              const Audio &kitA,const Audio &kitB,const Parts &first,const Parts &second,
              const PairFit &pair,const Blend &p,Texture shape,double center,double beat) {
        if (options.empty() || pair.delayed || pair.similarity<.43 ||
            pair.clash>.45 || p.beats<12 || beat<=0) return;
        const auto at=[&](int n) {
            if (!p.tempoRamp) return center+n*beat;
            return tempo::beatTime(p,tempo::fraction(p,center)*p.beats+n);
        };
        for (const auto &s:options) {
            // The early stem and sub keep the groove. Only the late stem
            // can take a turn without undoing a swap already heard.
            const bool kit=s.swap.drums>s.swap.music;
            if (s.method.beats<12 || (kit && shape==Texture::Impact) ||
                (!kit && shape==Texture::Melodic && pair.harmony<.48) ||
                (kit && p.dropAt>0. && pair.bass>.53)) continue;
            const double finish=kit?s.swap.drums:s.swap.music;
            for (int beats:{8,4}) {
                const double x=at(-2*beats), y=at(-beats);
                if (x<s.span.start+.42*beat || y-x<.90*beats*beat || center-y<.90*beats*beat ||
                    finish<center+.48*beat || finish+beat>s.span.finish) continue;
                // Judge the proposed call itself. A singer at the final
                // handoff says little about the space two bars earlier.
                if (!kit) {
                    double voiced=0, dry=0;
                    for (int i=int(x*rate);i<int(y*rate);i+=8) {
                        voiced+=power(first.voice[i]);
                        dry+=power(a[i]);
                    }
                    if (voiced>.16*dry || (shape==Texture::Vocal && voiced>.055*dry)) continue;
                }
                const Timbre preview(b,kitB,second,x,y), original(a,kitA,first,x,y);
                const Timbre response(a,kitA,first,y,center), next(b,kitB,second,y,center);
                const double fit=std::min(preview.match(original),response.match(next));
                if (fit<(kit?.76:.58)) continue;
                const double red=kit ? preview.kit : preview.bed;
                const double blue=kit ? response.kit : response.bed;
                const double held=kit ? original.kit : original.bed;
                const double ratio=std::min(red,blue)/std::max(.001,std::max(red,blue));
                if (std::min(red,blue)<.024 || ratio<.52 || red<.52*held || red>1.85*held) continue;
                const double strength=.44*fit+.40*ratio+.16*(beats==8 && shape==Texture::Groove ? 1. : .65);
                // With the same call and answer a longer supported span
                // gives the listener room to hear both before the last swap.
                if (strength<quality || (strength==quality && s.method.beats<=stage.method.beats)) continue;
                stage=s;
                stage.method.arrangement=Arrangement::Return;
                drums=kit;
                from=x;
                back=y;
                end=center;
                edge=beat*(shape==Texture::Groove ? .83 : kit ? .32 : .56);
                quality=strength;
            }
        }
        if (quality>0) energy.resize((a.size()+stride-1)/stride);
    }

    void apply(Envelope &g,double t,double common) const {
        if (t<=from-edge*.5 || t>=end+edge*.5) return;
        const double change=ease(.5+(t-from)/edge), restore=ease(.5+(t-back)/edge);
        const double hold=change*ease(.5+(end-t)/edge);
        double &a=drums ? g.left.rhythm : g.left.tone;
        double &b=drums ? g.right.rhythm : g.right.tone;
        // Keep a quieter answer under the foreground instead of gating
        // it out. The audible lead still has to reverse in the final mix.
        const double support=drums ? .27 : .31;
        const double theta=std::lerp(std::numbers::pi/2-support,support,restore);
        a=std::lerp(a,std::cos(theta),hold);
        b=std::lerp(b,std::sin(theta),hold);
        const double norm=std::sqrt(std::max(1.e-9,a*a+b*b+2.*common*a*b));
        a=std::lerp(a,a/norm,hold);
        b=std::lerp(b,b/norm,hold);
    }

    // Meter just the exchanged part, excluding both vocals and the sub.
    double part(Stereo dry,Stereo kit,Stereo v,Stereo low,const Gains &g,
                const Channel &l,const Channel &r) const {
        if (drums) return g.rhythm*g.rhythm*power({float(kit.left-l.drumBass),float(kit.right-r.drumBass)});
        return g.tone*g.tone*power({float(dry.left-kit.left-v.left-low.left-l.bass),
                                    float(dry.right-kit.right-v.right-low.right-r.bass)});
    }

    void measure(int i,double a,double b,double output) {
        if (i%stride || i<from*rate || i>=end*rate) return;
        const auto frame=energy[i/stride];
        auto &side=i<back*rate ? call : answer;
        side.a+=frame.a*a*a;
        side.b+=frame.b*b*b;
        (i<back*rate ? callTotal : answerTotal)+=output;
    }

    void compare(MixTrial &trial) const {
        if (trial.veto) return;
        if (call.b<1.8*call.a || answer.a<1.8*answer.b || std::min({call.b,answer.a,callTotal,answerTotal})<=0 ||
            call.b<.045*callTotal || answer.a<.045*answerTotal) trial.veto="buried return";
        else if (std::min(callTotal,answerTotal)<.60*std::max(callTotal,answerTotal)) trial.veto="uneven return";
        else trial.score-=.23*quality*unit(std::min(call.b/callTotal,answer.a/answerTotal)/.15);
    }
};
} // namespace limusic::layers
