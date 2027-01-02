// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_entry.h"
#include "dj_drop.h"
#include <QJsonArray>
#include <QJsonObject>
#include <numeric>

namespace limusic::phrase {
inline double unit(double x) { return std::clamp(x,0.,1.); }

// Compare changes at corresponding subdivisions of consecutive bars. A
// stationary kick or a sustained chord cancels out of this representation.
struct Movement {
    std::array<double,8*13> change{};
    double power=0.;
    Movement(const Edge &e,double t,double beat) {
        for (int i=0;i<8;++i) {
            const auto &a=e.at(t+(.25+.5*i)*beat), &b=e.at(t+(4.25+.5*i)*beat);
            change[i*13]=b.voice-a.voice;
            for (int j=0;j<12;++j)
                change[i*13+1+j]=b.tonal*b.chroma[j]-a.tonal*a.chroma[j];
        }
        power=std::inner_product(change.begin(),change.end(),change.begin(),0.);
    }
    double match(const Movement &other) const {
        if (std::min(power,other.power)<.25) return 0.;
        const double dot=std::inner_product(change.begin(),change.end(),other.change.begin(),0.);
        return unit((2.*dot/(power+other.power)-.52)/.48);
    }
};

inline double recurrence(const Edge &b,double t,double beat) {
    const Movement here(b,t,beat);
    if (here.power<.25) return 0.;
    double best=0.;
    for (int bars=-64;bars<=64;++bars) {
        const double at=t+bars*4*beat;
        if (std::abs(bars)<4 || at<b.first || at+8*beat>b.slices.size()/8.) continue;
        best=std::max(best,here.match(Movement(b,at,beat)));
    }
    return best;
}

inline double leadOnset(const Edge &b,double at,double beat) {
    for (double t=at-.5*beat;t<=at+2*beat;t+=.0625) {
        const auto &first=b.at(t), &next=b.at(t+.125);
        if (std::min(first.voice,next.voice)<.35 || std::min(first.energy,next.energy)<.30) continue;
        if (std::max(b.at(t-.125).voice,b.at(t-.25).voice)<.20) return t;
    }
    return -1.;
}

inline double support(const QJsonArray &hints,double onset,double repeat) {
    if (onset<0.) return 0.;
    double best=0.;
    for (qsizetype i=0;i<std::min<qsizetype>(hints.size(),1000);++i) {
        const auto row=hints.at(i).toArray();
        if (row.size()!=4) continue;
        const double start=row.at(0).toDouble(-1.), end=row.at(1).toDouble(-1.);
        const double hook=row.at(2).toDouble(-1.), boundary=row.at(3).toDouble(-1.);
        if (!(start>=0 && end>=start+.2 && end<=start+15. && std::abs(start-onset)<=.20 &&
              hook>=0 && hook<=1 && boundary>=0 && boundary<=1)) continue;
        best=std::max(best,boundary*(.012+.010*hook*repeat));
    }
    return best;
}

inline bool clocked(const Edge &e,double t,double step) {
    if (e.period>0. && e.certainty>=.61) {
        const double octaves=std::log2(step/e.period);
        return std::abs(octaves-std::round(octaves))<.035;
    }
    for (const auto &local:e.phrases)
        if (local.fit>=.5 && std::abs(local.step/step-1.)<.02 && std::abs(local.time-t)<.08) return true;
    return false;
}

// Follow the shared beat grid in source time, including through a tempo glide.
inline double compatibility(const Edge &a,const Edge &b,double x,double y,double da,double db,
                            double before,double after) {
    double voice=0., clash=0., common=0., weight=0.;
    for (double i=.125-std::min(before,8.);i<std::min(after,8.);i+=.25) {
        const auto &u=a.at(x+i*da), &v=b.at(y+i*db);
        const double w=1.-std::abs(i)/12.;
        weight+=w;
        voice+=w*std::min(u.voice,v.voice);
        if (std::min(u.tonal,v.tonal)<.22) continue;
        double harsh=0., fit=0.;
        for (int k=0;k<12;++k) {
            harsh+=u.chroma[k]*(v.chroma[(k+1)%12]+v.chroma[(k+11)%12]+.76*v.chroma[(k+6)%12]);
            fit+=u.chroma[k]*(v.chroma[k]+.4*(v.chroma[(k+5)%12]+v.chroma[(k+7)%12]));
        }
        const double strength=w*std::sqrt(u.tonal*v.tonal);
        clash+=strength*unit(harsh-fit);
        common+=strength*unit(fit);
    }
    if (voice>.22*weight || clash>.25*weight) return -1.;
    return (.15*common-.50*clash-.42*voice)/weight;
}

// Reward a continuous line over another deck's clear backing. Alternating
// fragments get less credit than the same amount of uninterrupted space.
inline double complement(const Edge &a,const Edge &b,double x,double y,double da,double db,
                         double before,double after) {
    double best=0., run[2]{}, occupied=0., length=0.;
    for (double i=.125-std::min(before,12.);i<std::min(after,8.);i+=.25) {
        const auto &u=a.at(x+i*da), &v=b.at(y+i*db);
        const auto room=[](const Slice &lead,const Slice &bed) {
            const double backing=unit((bed.energy-.18)/.5)*unit((.36-bed.voice)/.26);
            return backing*unit((lead.voice-.10)/.28);
        };
        const double support[2]{room(u,v),room(v,u)};
        for (int j=0;j<2;++j) {
            run[j]=support[j]>.06 ? run[j]+.25*support[j] : std::max(0.,run[j]-.35);
            best=std::max(best,run[j]);
        }
        occupied+=.25*std::min(u.voice,v.voice);
        length+=.25;
    }
    return unit(best/4.)-.65*unit(occupied/std::max(1.,length)/.28);
}

// Compare each possible outgoing cycle with the following incoming line.
// The separated audio still has to confirm the line, backing and harmony.
inline double loopFit(const Edge &a,const Edge &b,double x,double y,double da,double db) {
    double best=0.;
    for (int n:{4,8,16}) {
        if (x-n*da<a.first || y+16*db>b.last) continue;
        double run=0., longest=0., supported=0.;
        for (int j=0;j<64;++j) {
            const auto &bed=a.at(x+(.125+.25*(j%(4*n))-n)*da);
            const auto &lead=b.at(y+(.125+.25*j)*db);
            const double room=unit((bed.energy-.18)/.5)*unit((.36-bed.voice)/.26);
            const double support=room*unit((lead.voice-.10)/.28);
            run=support>.06 ? run+.25*support : std::max(0.,run-.35);
            longest=std::max(run,longest);
            supported+=.25*support;
        }
        best=std::max(best,.6*unit(longest/4.)+.4*unit(supported/8.));
    }
    return best;
}

// Removing an unwarped pickup exposes the exact shared bars for a new
// audition. Both source endpoints and the handoff must stay put.
inline Blend sharedBars(Blend p) {
    if (!p.layerIntro || p.tempoRamp || p.beats<8 || p.bpm<=0. || !p.swap ||
        std::abs(p.rightSpan-p.duration)>1./rate) return p;
    const double prefix=p.duration-p.beats*60./p.bpm;
    const double left=p.leftSpan-prefix;
    if (prefix<.001 || left<=0. || p.bassSwap<=prefix || p.bassSwap>=p.duration ||
        std::abs(std::log(left/(p.duration-prefix)))>.075) return p;
    p.start+=prefix;
    p.cue+=prefix;
    p.duration-=prefix;
    p.leftSpan=left;
    p.rightSpan-=prefix;
    p.bassSwap-=prefix;
    p.center=p.bassSwap/p.duration;
    p.layerIntro=false;
    return p;
}

// Rank already verified cue pairs as well. These can have different clocks
// from the opening plan, e.g. after an unmetered intro.
inline double placement(const Edge &a,const Edge &b,const Blend &p,double x,double y) {
    if (p.layerIntro || p.beats<8 || p.duration<=0.) return 0.;
    const double da=p.leftSpan/p.beats, db=p.rightSpan/p.beats;
    if (std::min(da,db)<.28 || std::max(da,db)>.9) return 0.;
    const double onset=leadOnset(b,y,db);
    const double crossing=std::min(a.at(x-.125).voice,a.at(x+.125).voice);
    const double attack=onset<0. ? 0. : 1.-std::abs(onset-y)/(3.*db);
    const double pre=std::clamp((x-p.start)/da,0.,double(p.beats));
    const double fit=compatibility(a,b,x,y,da,db,pre,p.beats-pre);
    return .12*attack+.10*recurrence(b,y,db)-.10*unit(crossing)+.18*fit+
           .27*complement(a,b,x,y,da,db,pre,p.beats-pre);
}

inline int select(Blend &p,const QJsonObject &req,const Edge &a,const Edge &b,int rank,double replayCue=-1.) {
    if (p.layerIntro || p.prependedBeats || p.beats<8 || p.beats>64 || a.drums.empty() || b.drums.empty() ||
        !(p.bpm>0. && p.duration>0. && p.duration<=30. && p.start>=0. && p.cue>=0. &&
          std::abs(p.duration*p.bpm/60.-p.beats)<.01 && b.dropLimit>0.)) return 0;
    const double da=p.leftSpan/p.beats, db=p.rightSpan/p.beats, bar=4*db;
    if (!(da>=.28 && db>=.28 && da<=.90 && db<=.90 && std::abs(std::log(da/db))<=.075)) return 0;
    if (p.tempoRamp && std::abs(p.duration-.5*(p.leftSpan+p.rightSpan))>.001) return 0;
    const double u=tempo::fraction(p,p.swap ? p.bassSwap : p.center*p.duration);
    const double x=p.start+u*p.leftSpan, original=p.cue+p.duration-(1.-u)*p.rightSpan;
    if (!(u>0. && u<1. && x>=a.first+4*da && p.start+p.leftSpan<=a.slices.size()/8.+.001 &&
          original>=0. && original<=b.slices.size()/8. && clocked(a,x,da))) return 0;
    const auto ref=drop::power(a,x-4*da,4*da);
    if (ref.level<.028 || entry::support(a,x-4*da,da).grid<.20) return 0;
    const auto hints=req["incomingPhrases"].toArray();
    const auto rhythm=std::max(.36,drums::similarity(a,b,p)-.14);
    const auto continuity=std::max(.47,drop::continuity(a,b,p)-.12);
    const double duration=req["incomingDuration"].toDouble();
    const double end=std::min(b.slices.size()/8.,duration>0 ? duration : b.slices.size()/8.);
    struct Candidate { Blend plan; double score; };
    std::vector<Candidate> options;
    for (int n=-16;n<=16;++n) {
        if (!n || std::abs(n)*bar>32.) continue;
        auto q=p;
        q.cue+=std::round(n*bar*rate)/rate;
        const double resume=q.cue+q.duration, first=resume-q.rightSpan;
        const double y=first+u*q.rightSpan;
        if (q.cue<0. || first<std::max(0.,b.first-.1) || resume+std::max(3.25,bar)>end ||
            y>b.dropLimit || y+2*bar>end || !clocked(b,y,db)) continue;
        const auto one=entry::support(b,y,db), two=entry::support(b,y+bar,db);
        if (std::min(one.grid,two.grid)<.21 || std::min(one.drum,two.drum)<.10 ||
            std::min(one.level,two.level)*b.rms<.58*ref.level ||
            std::min(one.low,two.low)*b.rms<(p.swap ? .48 : .32)*ref.low) continue;
        const double kick=house::kick(b,y);
        if (kick<.085 && pickup::pulse(b,y)<.42) continue;
        if (p.houseGroove && house::impact(b,y,house::reference(a,x))<.68) continue;
        const double match=drums::similarity(a,b,q), hold=drop::continuity(a,b,q);
        if (match<rhythm || hold<continuity) continue;
        const double fit=compatibility(a,b,x,y,da,db,p.beats*u,p.beats*(1.-u));
        if (fit<-.25 || std::min(b.at(y-.16).voice,b.at(y+.125).voice)>.40) continue;
        if (p.dropAt>0.) {
            // A syncopated downbeat can be supported by two bars of measured
            // percussion even if fewer than six of eight beats are kicks.
            const bool syncopated=!p.houseGroove && b.certainty>=.68 &&
                std::min(one.grid,two.grid)>=.35 && std::min(one.drum,two.drum)>=.20 &&
                match>=.50 && kick>=.085;
            if (ref.low<.006 || y+4*bar>end || (!syncopated && !drop::grid(b,y,db).strong())) continue;
            q.dropFloor=drop::floor(b,y,db,ref);
            if (q.dropFloor<std::max(.47,p.dropFloor-.12)) continue;
            q.dropAt=y;
        }
        const auto prior=entry::support(b,y-bar,db);
        const double lift=unit(std::max({one.drum-prior.drum,one.level-prior.level,one.low-prior.low}));
        const double onset=leadOnset(b,y,db), repeat=recurrence(b,y,db);
        const double change=unit(Movement(b,y-bar,db).power/3.);
        if (onset<0. && repeat<.16 && lift<.12 && change<.18) continue;
        const double attack=onset<0. ? 0. : 1.-std::abs(onset-y)/(3.*db);
        double downbeat=unit(3.*kick);
        if (b.barConfidence>=.25 && std::abs(std::remainder(y-b.strongBeat,bar))<.16*db)
            downbeat+=.5;
        q.shiftedBars=true;
        if (q.houseGroove) q.houseShiftBars+=n;
        const double space=complement(a,b,x,y,da,db,p.beats*u,p.beats*(1.-u));
        const double cycle=req["loopBars"].toInt()>0 && !req.contains("sectionRank") ? loopFit(a,b,x,y,da,db) : 0.;
        const double score=.38*cycle+.24*space+.32*match+.35*hold+.12*std::min(one.grid,two.grid)+fit+.065*downbeat+
            .16*attack+.15*repeat+.08*lift+.07*change-.004*std::abs(n)+support(hints,onset,repeat);
        options.push_back({q,score});
    }
    std::stable_sort(options.begin(),options.end(),[](const Candidate &x,const Candidate &y) {
        return x.score>y.score;
    });
    if (rank>=0 && rank<int(options.size())) {
        if (replayCue<0.) p=options[rank].plan;
        else {
            // Loop and phrase searches rank the same safe entries differently.
            for (const auto &candidate:options)
                if (std::abs(candidate.plan.cue-replayCue)<.0001) {
                    p=candidate.plan;
                    return int(options.size());
                }
            return 0;
        }
    }
    return int(options.size());
}
} // namespace limusic::phrase
