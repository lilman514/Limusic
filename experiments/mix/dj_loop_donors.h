// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_entry.h"
#include "dj_lead.h"

namespace limusic::layers::loop {
inline int frame(double t) { return int(std::lround(t*rate)); }

struct Grid {
    const Blend &p;
    double pivot;
    double origin=0., nativeLeft=0., nativeRight=0.;

    double leftStep() const { return nativeLeft>0. ? nativeLeft : p.leftSpan/p.beats; }
    double rightStep() const { return nativeRight>0. ? nativeRight : p.rightSpan/p.beats; }
    double leftTime(int relative) const {
        return origin+(pivot+relative)*leftStep();
    }
    double entry() const { return p.cue+p.duration-p.rightSpan+origin+pivot*rightStep(); }
    double at(int relativeBeats) const {
        const double k=pivot+relativeBeats;
        if (nativeLeft>0.) {
            // The pickup and material outside the stretched window run at native speed.
            if (k<0) return leftTime(relativeBeats);
            const double right=origin+k*rightStep();
            if (right>p.rightSpan) return p.duration+right-p.rightSpan;
            return origin+k*60./p.bpm;
        }
        if (k<0) return k*leftStep();
        return k<=p.beats ? tempo::beatTime(p,k) : p.duration+(k-p.beats)*rightStep();
    }
};

struct Window {
    int beats=0, offset=0;
    bool operator==(const Window &) const = default;
};

struct Donors {
    Window kit,music;
    int options=0;
    double gain=0.;
    bool safeBase=true, solo=false;
};

// A gap can hide a usable phrase just before the last few bars.
// Keep the most recent complete cycle as the fallback when possible.
inline Window donor(const Edge &a,const Grid &g,int limit,int beats,int room,int maxCycle=64) {
    const auto &p=g.p;
    const double period=g.leftStep(), pivot=p.start+g.leftTime(0);
    Window best;
    int span=0;
    for (int k=4;k<=limit;k+=4) {
        const double time=pivot-k*period;
        if (time<.05 || -frame(g.at(-k))>room) break;
        const auto bar=entry::support(a,time,period);
        if (bar.grid<.18 || bar.drum<.08 || bar.level<.27) {
            if (best.beats) break;
            span=0;
            continue;
        }
        span+=4;
        if (span<=maxCycle && !(span&(span-1)) && 8*span>=beats) best={span,k-span};
    }
    return best;
}

struct Signal {
    std::array<double,16> bins{};
    double rms=0, bleed=0;
};

inline Signal describe(const Audio &part,const Audio &voice,int begin,int end) {
    Signal s;
    double level=0, vocal=0, together=0;
    int n=0;
    for (int i=begin;i<end;i+=6) {
        const auto &a=part[i], &v=voice[i];
        const double x=power(a);
        s.bins[16*(i-begin)/(end-begin)]+=x;
        level+=x;
        vocal+=power(v);
        together+=.5*(a.left*v.left+a.right*v.right);
        ++n;
    }
    s.rms=std::sqrt(level/std::max(1,n));
    for (auto &x:s.bins) x=std::sqrt(x/(.0001+level));
    if (vocal>.000144*n) s.bleed=std::abs(together)/std::sqrt(.0001+level*vocal);
    return s;
}

inline double pattern(const Signal &a,const Signal &b) {
    double delta=0;
    for (int k=0;k<16;++k) delta+=std::abs(a.bins[k]-b.bins[k]);
    return 1.-unit(delta/3.);
}

// Compare the exact handles that overlap at the splice, including polarity.
inline double seamFit(const Audio &part,int from,int to) {
    double sum=0, delta=0;
    for (int i=0;i<rate/100;++i) {
        const auto &a=part[from+i], &b=part[to+i];
        sum+=power(a)+power(b);
        delta+=power({a.left-b.left,a.right-b.right});
    }
    // An empty handle carries no phase evidence. Normalize measured pairs
    // by their own energy so polarity scores do not depend on loudness.
    return sum<.001 ? .5 : 1.-unit(.5*delta/sum);
}

struct Bar {
    int begin=0,end=0;
    Signal kit,music;
    std::array<Slice,8> pitch{};
    double grid=0, boundary=0;
};

inline std::vector<Bar> sourceBars(const Grid &g,int history,int limit,const Audio &kit,
                                   const Audio &music,const Audio &voice,const Edge &a,const Overlap &o) {
    const double period=g.leftStep();
    std::vector<Bar> bars;
    for (int k=limit;k>=4;k-=4) {
        Bar s;
        s.begin=history+frame(g.at(-k));
        s.end=history+frame(g.at(4-k));
        if (s.begin<0 || s.end+rate/100>int(std::min({kit.size(),music.size(),voice.size()}))) continue;
        const double t=g.leftTime(-k);
        const auto support=entry::support(a,g.p.start+t,period);
        s.kit=describe(kit,voice,s.begin,s.end);
        s.music=describe(music,voice,s.begin,s.end);
        if (support.grid>=.18 && support.drum>=.08 && support.level>=.27) {
            s.grid=unit(.5*support.grid+support.drum);
            const double at=double(s.begin)/rate;
            const double before=leadRms(voice,at-.5*period,at);
            const double after=leadRms(voice,at,at+.5*period);
            const double edge=at>=.5*period ? ease(std::abs(before-after)/(.02+std::max(before,after))) : 0.;
            const double rest=ease(1.-leadRms(voice,at-.055,at+.055)/.015);
            s.boundary=.55*edge+.20*rest;
            for (const auto &line:o.outgoingPhrases) {
                const double error=std::min(std::abs(line[0]-o.outgoingOrigin-t),std::abs(line[1]-o.outgoingOrigin-t));
                const double hint=unit(line[3])*(.5+.5*unit(line[2]))*ease(1.-error/period);
                s.boundary=std::max(s.boundary,hint*std::max(edge,rest));
            }
        }
        for (int i=0;i<8;++i) s.pitch[i]=pitchAt(music,s.begin+(2*i+1)*(s.end-s.begin)/16);
        bars.push_back(s);
    }
    return bars;
}

struct Target {
    Signal kit,backing,foreground;
    std::array<Slice,8> voice{},bass{};
    std::array<double,8> singing{},low{};
};

inline std::vector<Target> targets(const Grid &g,int beats,const Audio &kit,const Parts &next,LeadFade lead,
                                   const Audio *backing=nullptr,const Audio *mix=nullptr) {
    // Fourfold decimation brings bass fundamentals into the pitch detector's
    // resolved range, two octaves higher with the same pitch classes.
    Audio low(next.bass.size()/4);
    for (int i=0;i<int(low.size());++i) {
        for (int j=0;j<4;++j) {
            low[i].left+=.25f*next.bass[4*i+j].left;
            low[i].right+=.25f*next.bass[4*i+j].right;
        }
    }
    std::vector<Target> result(beats/4);
    for (int j=0;j<beats;j+=4) {
        auto &s=result[j/4];
        const int from=frame(g.at(j)), to=frame(g.at(j+4));
        s.kit=describe(kit,next.voice,from,to);
        if (backing && mix) {
            s.backing=describe(*backing,next.voice,from,to);
            s.foreground=describe(*mix,next.voice,from,to);
        }
        for (int k=0;k<8;++k) {
            const int i=from+(2*k+1)*(to-from)/16;
            const double t=double(i)/rate;
            s.singing[k]=lead.gain(t)*ease((leadRms(next.voice,t-.060,t+.060)-.008)/.036);
            s.low[k]=ease((leadRms(next.bass,t-.060,t+.060)-.008)/.045);
            if (s.singing[k]>.01) s.voice[k]=pitchAt(next.voice,i);
            if (s.low[k]>.01) s.bass[k]=pitchAt(low,i/4);
        }
    }
    return result;
}

template<class Friction>
double consonance(const Slice &x,const Slice &y,Friction friction) {
    if (std::min(x.tonal,y.tonal)<.22) return .5;
    double fit=0;
    for (int i=0;i<12;++i)
        fit+=x.chroma[i]*(y.chroma[i]+.4*(y.chroma[(i+5)%12]+y.chroma[(i+7)%12]));
    return unit(.5+.5*unit(fit)-3.*friction(x,y));
}

// A riff can be loud on average yet disappear under every other kick.
// Compare each sixteenth with the backing being replaced and look for
// gaps under the entering voice, including the wrap back to bar one.
inline double coverage(const Signal &music,const Target &target) {
    if (target.foreground.rms<=0.) return 0.;
    double support=0., worst=1.;
    for (int i=0;i<16;++i) {
        const double required=std::max(.25*target.foreground.rms*target.foreground.bins[i],
                                       target.backing.rms*target.backing.bins[i]);
        const double actual=music.bins[i]*music.rms;
        const double fit=(.002+std::min(required,actual))/(.002+std::max(required,actual));
        support+=fit/16.;
        worst=std::min(worst,fit);
    }
    return .7*support+.3*worst;
}

template<class Friction>
Donors chooseDonors(const std::vector<Bar> &bars,const std::vector<Target> &target,
                    const Audio &kit,const Audio &music,Window base,int limit,Friction friction,bool nativeKit=false,Window *reserve=nullptr) {
    Donors choice{base,base};
    const int count=int(bars.size()), length=int(target.size());
    if (!count || !length) return {};
    for (const bool drum:{true,false}) {
        const auto &part=drum ? kit : music;
        const auto signal=[&](int k)->const Signal& {return drum ? bars[k].kit : bars[k].music;};
        const auto &prior=signal(count-1);
        double baseline=-1., best=-1., supported=-1.;
        Window pick=base;
        for (int n=1;n<=count && 4*n<=limit;n*=2) {
            if (8*n<length) continue;
            for (int offset=0;offset+n<=count;++offset) {
                const Window candidate{4*n,4*offset};
                const int start=count-offset-n, last=start+n-1;
                ++choice.options;
                double consistency=0, grid=0, leakage=0;
                bool safe=true;
                for (int k=start;k<=last;++k) {
                    const auto &s=signal(k), &prev=signal(k==start ? last : k-1);
                    const double ratio=std::min(s.rms,prev.rms)/(.001+std::max(s.rms,prev.rms));
                    if (s.rms<(drum?.012:.010) || s.bleed>.38 || !bars[k].grid || ratio<.37) safe=false;
                    consistency+=.55*ratio+.45*pattern(s,prev);
                    grid+=bars[k].grid;
                    leakage+=unit((s.bleed-.08)/.23);
                }
                if (!safe) continue;
                const int first=bars[start].begin;
                const double join=seamFit(part,first,bars.back().end);
                const double wrap=seamFit(part,first,bars[last].end);
                double fit=0, weight=0;
                for (int j=0;j<length;++j) {
                    const auto &b=bars[start+j%n];
                    const auto &t=target[j];
                    if (drum) {
                        if (j*2>length) break;
                        const double w=j*2==length ? .25 : 1.;
                        fit+=w*pattern(b.kit,t.kit);
                        weight+=w;
                    } else for (int i=0;i<8;++i) {
                        const double v=t.singing[i], bass=.65*t.low[i];
                        fit+=v*consonance(b.pitch[i],t.voice[i],friction)
                             +bass*consonance(b.pitch[i],t.bass[i],friction);
                        weight+=v+bass;
                    }
                }
                const double match=weight>.5 ? fit/weight : .5;
                const double continuity=.12*join+.10*wrap+.10*pattern(prior,signal(start));
                const double score=continuity+(.17*consistency+.09*grid-.17*leakage)/n+
                    .40*match+.02*bars[start].boundary*bars[start].grid-
                    .032*std::log2(double(length)/n)-.01*offset/count;
                if (!drum && reserve) {
                    double minimum=1., average=0.;
                    for (int j=0;j<length;++j) {
                        const double fit=coverage(bars[start+j%n].music,target[j]);
                        minimum=std::min(minimum,fit);
                        average+=fit/length;
                    }
                    const double filled=score+.45*minimum+.35*average;
                    if (filled>supported) {supported=filled; *reserve=candidate;}
                }
                if (candidate==base) baseline=score;
                if (score>best) {best=score;pick=candidate;}
            }
        }
        if (best<0. && drum && nativeKit) {
            choice.kit={};
            choice.safeBase=false;
            continue;
        }
        if (best<0.) return {};
        if (baseline<0. || best>baseline+.035) {
            (drum ? choice.kit : choice.music)=pick;
            if (baseline<0.) choice.safeBase=false;
            else choice.gain+=.5*(best-baseline);
        }
    }
    return choice;
}
} // namespace limusic::layers::loop
