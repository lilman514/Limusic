// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_lead.h"
#include <string_view>

namespace limusic::structure {
using layers::ease;
using layers::leadRms;
using layers::unit;

struct Vocal {
    double edge=-1., change=0., held=0.;
};

// Look for an observed onset or release near the selected vocal cue.
// Neither the gate flags nor a lyric timestamp can create a boundary.
inline Vocal vocal(const Audio &dry,const Audio &voice,double gate,double beat,bool entering) {
    Vocal v;
    if (gate<.06 || voice.empty()) return v;
    const auto presence=[&](double a,double b) {
        const double level=leadRms(voice,a,b);
        const double share=level/(.008+leadRms(dry,a,b));
        return ease((level-.009)/.025)*ease((share-.09)/.21);
    };
    const double reach=std::clamp(.85*beat,.24,.46);
    v.held=std::min(presence(gate-.085,gate),presence(gate,gate+.085));
    for (int k=-int(reach/.025);k<=int(reach/.025);++k) {
        const double t=gate+.025*k;
        if (t<.12 || (t+.12)*rate>std::min(dry.size(),voice.size())) continue;
        const double before=presence(t-.12,t), after=presence(t,t+.12);
        const double loud=entering ? after : before, rest=entering ? before : after;
        const double low=entering ? leadRms(voice,t-.08,t) : leadRms(voice,t,t+.08);
        if (loud<.45 || rest>.15 || low>.012) continue;
        const double change=(loud-rest)*(1.-.40*std::abs(t-gate)/reach);
        if (change>v.change) { v.edge=t; v.change=change; }
    }
    return v;
}

inline double sourceTime(const Blend &p,double t,bool entering) {
    const double span=entering ? p.rightSpan : p.leftSpan;
    if (t>=p.duration) return span+t-p.duration;
    if (p.tempoRamp) return span*tempo::fraction(p,t);
    const double lock=!entering && p.layerIntro && p.bpm>0 ? p.duration-p.beats*60./p.bpm : 0.;
    return t<=lock ? t : lock+(t-lock)*(span-lock)/(p.duration-lock);
}

struct Evidence {
    double weight=0., repeat=0.;
};

inline Evidence proof(const std::vector<std::array<double,4>> &lines,const Blend &p,
                      const Vocal &v,double origin,bool entering) {
    if (v.edge<0. || v.change<.40) return {};
    const double at=origin+sourceTime(p,v.edge,entering);
    Evidence best;
    for (const auto &line:lines) {
        if (line[0]<0. || !(line[1]>line[0]) || !(line[3]>=.35)) continue;
        const double error=std::abs(at-line[entering ? 0 : 1]);
        if (error>.24) continue;
        const double confidence=unit(line[3])*(.75+.25*unit(line[2]))*v.change;
        if (confidence>best.weight) best={confidence,unit(line[2])};
    }
    return best;
}

struct Groove {
    double kit=0, pulse=0, level=0, voice=0, floor=0;
    int beats=0;
    bool steady() const { return beats>=2 && pulse>.55 && kit>.018 && floor>.32; }
};

// Beat-by-beat measurements avoid rewarding one loud pickup followed by a rest.
inline Groove groove(const Audio &dry,const Audio &voice,const Audio &kit,
                     double anchor,double beat,int sign,double offset=0.) {
    Groove g;
    double low=1.e6;
    for (int k=0;k<4;++k) {
        const double t=anchor+(sign>0 ? k : -k-1)*beat;
        const double s=t-offset;
        if (s<-.0001 || t<-.0001 || (t+beat)*rate>dry.size()+1. || (s+beat)*rate>kit.size()+1.) break;
        const double drums=leadRms(kit,s,s+beat);
        double peak=0;
        for (int j=0;j<4;++j) peak=std::max(peak,leadRms(kit,s+j*.25*beat,s+(j+1)*.25*beat));
        const double level=leadRms(dry,t,t+beat);
        g.pulse+=ease((drums-.008)/.018)*ease((peak/(.001+drums)-1.02)/.33);
        g.level+=level;
        g.voice+=leadRms(voice,t,t+beat);
        g.kit+=drums;
        low=std::min(low,drums);
        ++g.beats;
    }
    if (g.beats) {
        g.kit/=g.beats;
        g.pulse/=g.beats;
        g.level/=g.beats;
        g.voice/=g.beats;
        g.floor=unit(low/(.001+g.kit));
    }
    return g;
}

// Compare the isolated line with a different complete phrase. A held
// note or a repeated kick alone is insufficient to establish a hook.
struct Contour {
    std::array<Slice,8> notes{};
    std::array<double,8> level{};
    int sung=0, changes=0;
    static double shared(const Slice &a,const Slice &b) {
        double value=0;
        for (int k=0;k<12;++k) value+=a.chroma[k]*b.chroma[k];
        return value;
    }
    Contour(const Audio &voice,double first,double beat) {
        if (first<0. || (first+4*beat)*rate>voice.size()+1.) return;
        for (int k=0;k<8;++k) {
            const double t=first+(k+.5)*.5*beat;
            level[k]=leadRms(voice,t-.07,t+.07);
            if (level[k]<.016) continue;
            notes[k]=pitchAt(voice,int(t*rate));
            if (notes[k].tonal<.25) continue;
            ++sung;
            if (k && notes[k-1].tonal>=.25 && shared(notes[k-1],notes[k])<.52) ++changes;
        }
    }
    bool repeats(const Contour &other) const {
        if (other.sung<5 || other.changes<2) return false;
        double match=0., error=0., power=0.;
        int n=0;
        for (int i=0;i<8;++i) {
            if (std::min(notes[i].tonal,other.notes[i].tonal)>=.25) {
                match+=shared(notes[i],other.notes[i]);
                ++n;
            }
            error+=std::abs(level[i]-other.level[i]);
            power+=level[i]+other.level[i];
        }
        return n>=5 && match>=.80*n && error<.24*power;
    }
};

inline const char *role(const Groove &g,const Groove &other,const Vocal &v,bool entering,
                        const Audio &voice,double beat,double edge,const Evidence &hint) {
    if (v.change>.55 && g.steady() && g.voice>.020) {
        const double start=entering ? v.edge : v.edge-4*beat;
        const Contour line(voice,start,beat);
        if (line.sung>=5 && line.changes>=2) {
            for (int n:{4,8,16})
                if (line.repeats(Contour(voice,start+(entering ? n : -n)*beat,beat))) return "Hook";
            if (hint.weight>.60 && hint.repeat>.67) return "Hook";
            if (line.changes>=4 && hint.weight>.50 && hint.repeat<.16 && edge>8*beat) return "Verse";
        }
    }
    if (edge>=0. && edge<=8.*beat && g.steady() && other.beats>=2 && other.voice<.012 &&
        other.level<.76*g.level && other.kit<.64*g.kit) return entering ? "Intro" : "Outro";
    if (entering && other.beats>=2) {
        if (g.steady() && other.kit<.46*g.kit && other.level<.79*g.level) return "Drop";
        if (g.beats>=2 && other.steady() && g.kit<.38*other.kit && g.level<.75*other.level) return "Breakdown";
    }
    if (v.change>.50) return entering ? "Vocal entry" : "Vocal release";
    if (v.held>.55) return "Sustained vocal";
    if (g.steady()) {
        if (g.voice<.012) return "Instrumental groove";
        if (g.voice>.026 && g.voice>.18*g.level) return "Vocal groove";
    }
    return "Unknown";
}

// Small signed scores for simultaneous pitch-class intervals. Diffuse
// spectra and quiet stems contribute little, with silence left neutral.
inline double intervals(const Slice &a,const Slice &b) {
    constexpr double weights[]={1.,-1.,-.24,.54,.62,.74,-.84,.84,.52,.48,-.24,-1.};
    double value=0;
    for (int i=0;i<12;++i)
        for (int j=0;j<12;++j) {
            const double x=a.chroma[i]*b.chroma[j];
            value+=x*x*weights[(j+12-i)%12];
        }
    return std::clamp(value,-1.,1.);
}

constexpr int stride=rate/8;
struct Harmony {
    double total=0, weight=0;
    void hear(const Audio &singer,int i,const Audio &bed,int j,double vocalGain,double bedGain) {
        if (i<0 || i>=int(singer.size()) || j<0 || j>=int(bed.size())) return;
        const auto level=[](const Audio &a,int k){return leadRms(a,double(k)/rate-.060,double(k)/rate+.060);};
        const double gain=std::min(vocalGain*level(singer,i),bedGain*level(bed,j));
        if (gain<.010) return;
        const auto x=pitchAt(singer,i), y=pitchAt(bed,j);
        const double tone=std::min(x.tonal,y.tonal);
        if (tone<.22) return;
        const double w=tone*ease((gain-.010)/.022);
        total+=w*intervals(x,y);
        weight+=w;
    }
    double score() const {return unit(.5+.5*total/std::max(4.,weight));}
};

struct Faders {
    std::vector<layers::Envelope> heard;
    template<class Curve>
    void capture(int size,Curve curve) {
        heard.clear();
        for (int i=stride/2;i<size;i+=stride) heard.push_back(curve(double(i)/rate));
    }
};

// Sample the winning faders only. A borrowed or retuned line has its own
// source clock, independent of the song's main vocal gate.
inline double paired(const Overlap &o,const Faders &faders,const Audio &a,const Audio &b,
                     const Audio &left,const Audio &right,const Audio &kitA,const Audio &kitB,
                     const Audio *phrase,int phraseStart) {
    Harmony fit;
    constexpr int radius=rate/10;
    Audio bed(2*radius);
    const bool reply=o.winner>=0 && std::string_view(o.trials.at(o.winner).method)=="vocal_reply";
    for (int k=0;k<int(faders.heard.size());++k) {
        const int i=k*stride+stride/2;
        const double t=double(i)/rate;
        const auto &g=faders.heard[k];
        for (const bool old:{true,false}) {
            const auto &dry=old ? b : a, &kit=old ? kitB : kitA, &other=old ? right : left;
            const Audio *singer=old ? &left : &right;
            int index=i;
            double gain=old ? g.left.lead : g.right.lead;
            const double tone=old ? g.right.tone : g.left.tone;
            if (phrase && old==o.remixOutgoing && t>=o.remixFrom && t<o.remixTo) {
                singer=phrase;
                index-=phraseStart;
            } else if (!old && reply && t>=o.replyFrom && t<o.replyTo) {
                index+=int(std::lround((o.replySource-o.replyFrom)*rate));
                gain=.55;
            }
            if (std::min(gain,tone)<.09) continue;
            const int size=int(std::min({dry.size(),other.size(),kit.size()}));
            for (int j=0;j<int(bed.size());++j) {
                const int q=i+j-radius;
                bed[j]=q<0 || q>=size ? Stereo{} : Stereo{dry[q].left-other[q].left-kit[q].left,
                                                         dry[q].right-other[q].right-kit[q].right};
            }
            fit.hear(*singer,index,bed,radius,gain,tone);
        }
    }
    return fit.score();
}

inline void assess(Overlap &o,const Blend &p,const Edge &x,const Edge &y,const Audio &a,const Audio &b,
                   const Audio &left,const Audio &right,const Audio &kitA,const Audio &music,int begin,
                   const Audio &kitB,double center,double beat,int cue,const Faders *faders=nullptr,
                   const Audio *phrase=nullptr,int phraseStart=0,int kitHistory=-1) {
    if (!o.stemMix || beat<=0. || p.duration<=0. || o.leadSwap<0. || o.vocalIn<0.) return;
    const auto release=vocal(a,left,o.leadSwap,beat,false), entry=vocal(b,right,o.vocalIn,beat,true);
    const auto before=groove(b,right,kitB,center,beat,-1);
    const auto next=groove(b,right,kitB,center,beat,1);
    const auto old=kitHistory>=0 ? groove(a,left,kitA,center,beat,-1,-double(kitHistory)/rate) :
                   faders ? groove(a,left,kitA,center,beat,-1) :
                            groove(a,left,kitA,center,beat,1,double(begin)/rate);
    const auto confirmedA=proof(o.outgoingPhrases,p,release,o.outgoingOrigin,false);
    const auto confirmedB=proof(o.incomingPhrases,p,entry,double(cue)/rate,true);
    const double head=double(cue)/rate+sourceTime(p,center,true)-y.first;
    const double tail=x.last-p.start-sourceTime(p,center,false);
    const auto after=faders ? groove(a,left,kitA,center,beat,1) : Groove{};
    o.entrySection=role(next,before,entry,true,right,beat,head,confirmedB);
    o.exitSection=role(old,after,release,false,left,beat,tail,confirmedA);
    const double hint=std::max(confirmedA.weight,confirmedB.weight);
    o.lyricSupport=hint>0.;
    double fit=.5+.095*(release.change+entry.change)-.08*std::min(release.held,entry.held);
    if (old.beats>=2 && next.beats>=2 && std::max(old.kit,next.kit)>.018) {
        const double power=unit(next.kit/(.001+old.kit));
        const double continuity=unit(next.level/(.008+old.level));
        const double clock=unit(std::min(x.certainty,y.certainty));
        fit+=.16*(power-.65)+.15*(next.floor-.55)+.10*(continuity-.70)
             +.10*(next.pulse-.5)*clock;
    }
    o.phraseFit=unit(fit+.025*hint);
    if (faders) o.phraseHarmony=paired(o,*faders,a,b,left,right,kitA,kitB,phrase,phraseStart);
    else {
        Harmony harmony;
        for (int i=stride/2;i<int(music.size());i+=stride) {
            const double t=double(begin+i)/rate;
            if (t<o.vocalIn || t>=o.musicAt) continue;
            harmony.hear(right,begin+i,music,i,1.,ease((o.musicAt-t)/(2.*beat)));
        }
        o.phraseHarmony=harmony.score();
    }
}
} // namespace limusic::structure
