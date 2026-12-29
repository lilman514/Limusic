// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_stagger.h"

namespace limusic::layers {

// Borrow only the upper percussion of the first full bar on the new groove.
// The two lead faders, kick subs and the eventual dry recording stay on
// their original clocks. No part of the complete incoming mix is repeated.
struct Interlude {
    Stagger stage{};
    int beats=0;

private:
    struct HighPass {
        double low=0, lower=0;
        float sample(double x) {
            low+=.027*(x-low);
            lower+=.032*(x-low-lower);
            return float(x-low-lower);
        }
    };
    struct Pattern {
        std::array<double,16> bin{};
        double energy=0;
        void add(int k,int count,Stereo s) {
            const double v=power(s);
            bin[16*k/count]+=v;
            energy+=v;
        }
        bool rhythmic() const {
            const double peak=*std::max_element(bin.begin(),bin.end());
            int active=0;
            for (int i=0;i<16;i+=4) active+=bin[i]+bin[i+1]>.055*energy;
            return active>=3 && peak>.092*energy && peak<.67*energy;
        }
        double match(const Pattern &other) const {
            double sum=0;
            for (int j=0;j<16;++j) sum+=std::sqrt(bin[j]*other.bin[j]);
            return unit(sum/std::sqrt(energy*other.energy+1.e-12));
        }
    };
    struct Bar {
        int first=0, count=0;
        double dry=0, native=0;
    };
    struct Frame { Stereo pad{}; float native=0; };
    std::vector<Frame> insert;
    int start=0;
    double target=0, end=0;
    mutable double heard=0, change=0;

public:
    template<class Fit>
    void plan(const Audio &a,const Audio &b,const Audio &kitA,const Audio &kitB,
              const Parts &first,const Parts &second,const PairFit &pair,const Blend &p,
              double center,double beat,double lock,const Overlap &o,Fit fit) {
        *this={};
        if (!o.deepMix || !pair.canIsolate || !p.swap || pair.delayed || pair.aligned>=.85 ||
            pair.rhythm<.30 || pair.similarity<.32 || p.beats<12 ||
            !(beat>=.25 && beat<=.85 && center>0 && center<p.duration)) return;
        const int frames=int(std::min({a.size(),b.size(),kitA.size(),kitB.size(),
                                       first.bass.size(),second.voice.size()}));
        const double pivot=tempo::fraction(p,center)*p.beats;
        if (!(pivot>=7.99 && pivot+4.<=p.beats+.01)) return;
        const auto at=[&](int n) {
            return p.tempoRamp ? tempo::beatTime(p,pivot+n) : center+n*beat;
        };
        const auto index=[&](int n) {return int(std::lround(at(n)*rate));};
        const int src=index(0), span=index(4)-src;
        constexpr int seam=rate/100;
        if (src<2*seam || span<rate/2 || src+span>frames || std::abs(at(0)-center)>.002) return;

        // Keep ten milliseconds of pre-roll for a continuous seam into
        // each repeated downbeat. Check transients and reject vocal leakage.
        Audio riff(span+seam);
        HighPass l,r;
        Pattern accents;
        double dry=0, vocal=0, correlation=0;
        for (int k=-2*seam;k<span;++k) {
            const int i=src+k;
            const auto d=kitB[i];
            const Stereo high{l.sample(d.left),r.sample(d.right)};
            if (k>=-seam) riff[k+seam]=high;
            if (k<0) continue;
            const auto v=second.voice[i];
            accents.add(k,span,high);
            dry+=power(b[i]);
            vocal+=power(v);
            correlation+=.5*(high.left*v.left+high.right*v.right);
        }
        if (!accents.rhythmic() || accents.energy<std::max(.00025*span,.014*dry) ||
            dry<.0008*span || std::abs(correlation)>.25*std::sqrt(accents.energy*vocal+.0001)) return;

        // Grow backwards by whole bars. If the next earlier bar has a
        // different groove or a long rest, keep the shorter viable pickup.
        std::vector<Bar> bars;
        double affinity=0;
        for (int n:{4,8,12,16}) {
            if (pivot+.01<n || at(-n)<lock-.0001) break;
            const int begin=index(-n), count=index(4-n)-begin;
            if (begin<0 || begin+count>src || count<rate/2 || count<.94*span || count>1.06*span) break;
            Pattern pulse,native;
            double bed=0, total=0;
            for (int k=0;k<count;k+=4) {
                const int i=begin+k;
                const auto x=a[i], d=kitA[i], s=first.bass[i];
                pulse.add(k,count,d);
                native.add(k,count,kitB[i]);
                bed+=power({x.left-d.left-s.left,x.right-d.right-s.right});
                total+=power(x);
            }
            const double match=pulse.match(accents);
            if (total<.0008*count/4 || bed<.04*total || !pulse.rhythmic() || match<.56 ||
                accents.energy/span<.018*total*4/count) break;
            const double strength=std::sqrt(native.energy*4*span/(count*accents.energy));
            const double support=native.rhythmic() ? unit(strength)*ease((native.match(accents)-.52)/.32) : 0.;
            bars.push_back({begin,count,total*4,support});
            affinity+=match;
        }
        if (bars.size()<2) return;
        start=bars.back().first;
        const double from=std::max({.1,lock,double(start)/rate});
        const double finish=std::min({p.duration-.1,at(4),double(frames)/rate-.1});
        if (center-from<7.1*beat || finish-at(2)<beat) return;
        insert.resize(src-start);
        // Fit one bar at a time to follow a tempo ramp. Bring back more of
        // the original hats and snares as their native pattern becomes clear.
        for (int j=int(bars.size())-1;j>=0;--j) {
            const auto &bar=bars[j];
            const int count=bar.count;
            const auto fitted=fit(riff,0,span+seam,count+seam,0,nullptr);
            if (int(fitted.size())!=count+seam) return;
            const double level=std::clamp(.39*std::sqrt(bar.dry*span/(count*accents.energy)),.60,1.95);
            const double gain=level*(1.-.05*(j%2));
            for (int k=bar.first==start ? 0 : -seam;k<count;++k) {
                auto &frame=insert[bar.first-start+k];
                const auto u=fitted[k+seam];
                if (!std::isfinite(u.left) || !std::isfinite(u.right)) return;
                const double pos=unit(double(k)/count);
                const double native=.64*bar.native*ease((bars.size()-j-1+pos)/bars.size());
                const double accent=1.+.08*ease(1.-pos*8.);
                const double volume=gain*accent*std::sqrt(1.-native*native);
                const double fade=k<0 ? ease(double(k+seam)/seam) : 1.;
                frame.pad.left=float(std::lerp(double(frame.pad.left),volume*u.left,fade));
                frame.pad.right=float(std::lerp(double(frame.pad.right),volume*u.right,fade));
                frame.native=float(std::lerp(double(frame.native),native,fade));
            }
            target+=bar.dry;
        }
        for (int k=0;k<seam;++k) {
            auto &frame=insert[insert.size()-seam+k];
            const float fade=float(ease(double(k)/seam));
            frame.pad.left*=1.-fade;
            frame.pad.right*=1.-fade;
            frame.native=std::lerp(frame.native,1.f,fade);
        }

        beats=int(bars.size())*4;
        end=center;
        stage.method={Method::Exchange,"stem_exchange",double(beats+4),Arrangement::Interlude};
        stage.swap.drums=at(2-beats);
        stage.swap.music=at(2);
        stage.swap.affinity=.70*affinity/bars.size()+.30*pair.similarity;
        stage.swap.musicSupport=0.;
        stage.span.start=from;
        stage.span.finish=finish;
        stage.span.color=unit(pair.harmony);
        stage.span.compatibility=.60*stage.swap.affinity+.20*pair.rhythm+.20*(1.-pair.clash);
        stage.span.house=p.houseGroove || p.dropAt>0;
        stage.span.separateLead=true;
    }

    Envelope curve(double t,double center,double beat,double common,double vocalA,double vocalB) const {
        auto g=stage.swap.curve(stage.span,t,center,beat,common,vocalA,vocalB);
        const double rise=ease((t-stage.span.start)/(stage.swap.drums-stage.span.start));
        const double leave=ease(.5+(t-center)/beat);
        // The outgoing kit softens first, then yields the rest at the bass swap.
        const double angle=std::numbers::pi*.5*(.5*rise+.30*ease((t-stage.swap.drums)/beat)+
                                                 .20*leave);
        const double x=std::cos(angle), y=std::sin(angle);
        const double norm=std::sqrt(std::max(1.,1.+2.*common*x*y));
        g.left.rhythm=x/norm;
        g.right.rhythm=y/norm;
        return g;
    }

    Stereo percussion(int i,Stereo kit) const {
        const int k=i-start;
        if (k<0 || k>=int(insert.size())) return kit;
        const auto &v=insert[k];
        return {v.pad.left+v.native*kit.left,v.pad.right+v.native*kit.right};
    }

    void replace(int i,Stereo &renderedB,Stereo originalKit,double lowL,double lowR,double gain) const {
        const int k=i-start;
        if (!beats || k<0 || k>=int(insert.size())) return;
        const auto &v=insert[k];
        const double l=gain*(v.pad.left+(v.native-1.)*(originalKit.left-lowL));
        const double r=gain*(v.pad.right+(v.native-1.)*(originalKit.right-lowR));
        renderedB.left+=float(l);
        renderedB.right+=float(r);
        heard+=gain*gain*power(v.pad);
        change+=.5*(l*l+r*r);
    }

    void compare(MixTrial &trial,double beat) const {
        trial.interludeFrom=stage.span.start;
        trial.interludeTo=end;
        trial.interludeBeats=beats;
        if (trial.veto) return;
        if (!beats || heard<.026*target || change<.008*target || heard>.48*target)
            trial.veto="buried interlude";
        else if (trial.lockedRun<.45*beats*beat || trial.locked<.60*beats*beat)
            trial.veto="short interlude";
        else trial.score-=.21*stage.swap.affinity*unit(trial.lockedRun/(beats*beat));
    }
};
} // namespace limusic::layers
