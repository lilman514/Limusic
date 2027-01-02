// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_layers.h"
#include "dj_loop_grid.h"
#include "dj_loop_balance.h"
#include <stdexcept>

namespace limusic::layers::loop {
inline Stereo upper(Stereo dry,Stereo vocal,Stereo kit,Stereo bass) {
    return {dry.left-vocal.left-kit.left-bass.left,dry.right-vocal.right-kit.right-bass.right};
}

inline Stereo blend(Stereo a,Stereo b,double w) {
    return {std::lerp(a.left,b.left,float(w)),std::lerp(a.right,b.right,float(w))};
}

// Keep a small handle beyond each bar. The first transient of the new
// cycle stays on the clock even if the two recordings have different BPMs.
template<class Fit>
Audio repeat(const Audio &part,const Grid &grid,int cycle,int beats,Fit fit,int history=0,int offset=0) {
    constexpr int seam=rate/100;
    const int begin=frame(grid.at(0));
    if (cycle<4 || cycle%4 || offset<0 || offset%4 || beats<cycle || beats%4 || history<0 ||
        history+begin+seam>int(part.size())) throw std::runtime_error("No complete instrumental bar");
    Audio out(frame(grid.at(beats))-begin+seam);
    std::copy_n(part.begin()+history+begin,seam,out.begin());
    for (int k=0;k<beats;k+=4) {
        const int s=k%cycle-cycle-offset;
        const int a=history+frame(grid.at(s)), b=history+frame(grid.at(s+4));
        const int x=frame(grid.at(k))-begin, y=frame(grid.at(k+4))-begin;
        if (a<0 || b+seam>int(part.size()) || y-x<rate/2 ||
            std::abs(std::log(double(b-a)/(y-x)))>.081)
            throw std::runtime_error("Unsteady loop clock");
        const auto bar=fit(part,a,b-a+seam,y-x+seam,0,nullptr);
        for (int i=0;i<seam;++i) out[x+i]=blend(out[x+i],bar[i],ease(double(i)/seam));
        std::copy(bar.begin()+seam,bar.end(),out.begin()+x+seam);
    }
    out.resize(out.size()-seam);
    return out;
}

struct Bed {
    Audio kit,music;
    Bed(const Audio &a,const Parts &parts) : kit(a.size()),music(a.size()) {
        Channel l,r;
        l.highPassBacking=r.highPassBacking=true;
        for (int i=0;i<int(a.size());++i) {
            const auto &d=parts.drums[i];
            const auto m=upper(a[i],parts.voice[i],d,parts.bass[i]);
            l.drumBass+=.017*(d.left-l.drumBass);
            r.drumBass+=.017*(d.right-r.drumBass);
            l.bass+=.017*(m.left-l.bass);
            r.bass+=.017*(m.right-r.bass);
            kit[i]={float(d.left-l.drumBass),float(d.right-r.drumBass)};
            music[i]={float(m.left-l.bass),float(m.right-r.bass)};
        }
    }
};

inline double limit(double peak,double weight) {
    const double width=.07*unit(weight), knee=1.-width;
    if (peak<=knee) return 1.;
    // Even the unprocessed edges of decoded float audio can exceed unity.
    return (knee+width*std::tanh((peak-knee)/std::max(width,1.e-10)))/peak;
}

inline Stereo combine(Stereo a,double x,Stereo b,double y) {
    return {float(a.left*x+b.left*y),float(a.right*x+b.right*y)};
}

// Anticipate hot bars without ducking a quiet vocal or flattening kicks.
inline double headroom(const Audio &a,const Audio &b,const Audio &u,const Audio &v,
                       int index,Balance gain,double center,double beat) {
    const int radius=frame(.24*beat);
    double old=0,next=0,mixed=0,over=0,frames=0;
    for (int i=std::max(0,index-radius);i<std::min(int(a.size()),index+radius);i+=4) {
        const auto z=combine(u[i],gain.a,v[i],gain.b);
        const double excess=std::max(0.,double(std::max(std::abs(z.left),std::abs(z.right)))-.98);
        over+=excess*excess;
        old+=power(a[i]);
        next+=power(b[i]);
        mixed+=power(z);
        ++frames;
    }
    if (!frames || mixed<.0003*frames) return 1.;
    const double x=(double(index)/rate-center)/beat;
    const double target=std::lerp(std::lerp(old,next,ease(.5+x/4.)),std::max(old,next),.5*ease(1.-std::abs(x)/4.));
    const double body=std::clamp(std::sqrt(target/mixed),.90,1.11);
    const double reserve=ease((std::sqrt(over/frames)-.009)/.05);
    return std::min(body,1.11-.205*reserve);
}

// A separated line can run straight through the chosen beat. Use a
// nearby breath, or exchange continuous material over the beat itself.
inline LeadFade phrasing(const reply::Track &singer,double cue,double beat,double limit,bool exit,bool certain) {
    for (const auto &line:singer.lines) {
        if (!line.clear() || line.onset()>=cue || line.release()<=cue) continue;
        if (singer.quiet(cue-.045,cue+.045,line.level)) break;
        const double after=std::min({limit-.08,cue+4*beat,line.release()+.10});
        double best=1., at=-1;
        for (double t=cue;t<=after;t+=.01) {
            if (singer.quiet(t-.045,t+.045,line.level)) return {t-.035,t+.035};
            const auto k=int(t*100);
            if (k<4 || k+5>=int(singer.frames.size())) continue;
            double low=0,around=0;
            for (int j=-4;j<=4;++j) low+=singer.frames[k+j].voice;
            for (int j=5;j<=18;++j) {
                const int index=exit ? k-j : k+j;
                if (index>=0 && index<int(singer.frames.size())) around+=singer.frames[index].voice;
            }
            const double ratio=low*14/(.001+9*around);
            if (ratio<.56 && ratio+.05*(t-cue)/beat<best) {
                best=ratio+.05*(t-cue)/beat;
                at=t;
            }
        }
        if (at<0 && line.duration()<4*beat)
            throw std::runtime_error("No safe break in vocal line");
        const double width=at>=0 ? .55*beat : 1.5*beat;
        if (at<0) at=cue;
        if (at+width*.5>=limit || at-width*.5<.1) throw std::runtime_error("No room for vocal release");
        return {at-width*.5,at+width*.5,false};
    }
    const double half=certain ? .012 : .0525;
    return {cue-half,cue+half};
}

// Only retune a complete isolated line. A voice crossing a join keeps
// its original key. Check the rendered phrase against the actual backing.
template<class Friction>
int tuneLine(Audio &voice,const Audio &bed,const reply::Track &singer,double from,double to,
             int budget,Friction friction) {
    constexpr double pad=.065;
    for (const auto &line:singer.lines) {
        const double x=line.onset(),y=line.release();
        if (!line.clear() || x-pad<from || y+pad>to || y-x<.55 ||
            !singer.quiet(x-pad,x,line.level) || !singer.quiet(y,y+pad,line.level)) continue;
        const int i=frame(x-pad),j=frame(y+pad);
        Audio v(voice.begin()+i,voice.begin()+j), b(bed.begin()+i,bed.begin()+j);
        const Harmony probe(b,v,friction);
        const int n=probe.best();
        if (!n || budget<250) continue;
        const auto adjusted=tune::shift(v,n,j-i,std::min(1400,budget));
        if (adjusted.size()!=v.size()) return 0;
        const auto check=Harmony(b,adjusted,friction).fits[2];
        if (!check.safe() || check.merit()<probe.fits[2].merit()+.055) return 0;
        for (int k=i;k<j;++k)
            voice[k]=blend(voice[k],adjusted[k-i],ease(double(std::min(k-i,j-1-k))/(.04*rate)));
        return n;
    }
    return 0;
}

inline int sectionLength(const Grid &g,int bars,int available) {
    for (int n=4*bars;n>=16;n/=2) {
        const int length=frame(g.at(n)+.32);
        if (length<=std::min(30*rate,available) && length>frame(g.p.duration+.25)) return n;
    }
    return 0;
}

inline bool steady(const Edge &b,const Grid &g,int beats) {
    const double period=g.rightStep();
    const double start=g.entry();
    const auto base=entry::support(b,start,period);
    int weak=0;
    for (int n=0;n<beats;n+=4) {
        const auto bar=entry::support(b,start+n*period,period);
        if (bar.level<.30*base.level || bar.low<.22*base.low) return false;
        if (bar.grid<.18 || bar.drum<.08) ++weak;
        else weak=0;
        if (weak>=2) return false;
    }
    return true;
}

// Audition complete phrase lengths before separating the stems. A longer
// loop can hide a breakdown until the exact moment the backing disappears.
inline int supportedLength(const Edge &a,const Edge &b,const Grid &g,int bars,int available) {
    for (int n=sectionLength(g,bars,available);n>=16;n/=2) {
        const int size=frame(g.at(n)+.32);
        if (size<=frame(g.p.duration+.25) || !steady(b,g,n)) continue;
        const double resume=double(drop::resumeFrame(g.p,size))/rate;
        const auto check=drop::landing(a,b,g.p,resume);
        if (check.sustain>=0. && check.sustain<.50) continue;
        if (resume+8*g.rightStep()<=b.slices.size()/8.) return n;
    }
    return 0;
}

template<class Friction,class Fit>
Audio render(Audio &a,Audio &b,const Audio &src,const Audio &dst,const Edge &x,const Edge &y,
             const Blend &p,int cue,double center,Overlap &o,Friction friction,Fit fit) {
    const double beat=60./p.bpm;
    const auto g=clockFor(p,x,y,center);
    const double similarity=drums::similarity(x,y,p);
    if (!o.deepMix || o.budgetMs<6000 || !p.swap || beat<.28 || beat>.8 ||
        std::min(x.certainty,y.certainty)<.61 || !reliable(g,center) ||
        (similarity<.49 && !sharedPulse(g,x,y)))
        throw std::runtime_error("No reliable instrumental loop grid");
    const int original=int(a.size()), next=cue+frame(p.rightSpan), old=frame(p.start)+frame(p.leftSpan);
    const int beats=supportedLength(x,y,g,o.loopBars,original+int(dst.size())-next-rate/2);
    if (!beats || next<0 || old<0) throw std::runtime_error("No runway for a full loop");
    const double finish=g.at(beats);
    const int size=frame(finish+.32), begin=frame(g.at(0)), stop=frame(finish);
    const int tail=std::max(0,std::min({size-original,int(src.size())-old,3*rate}));
    if (tail) a.insert(a.end(),src.begin()+old,src.begin()+old+tail);
    a.resize(size);
    b.insert(b.end(),dst.begin()+next,dst.begin()+next+size-original);
    const int maxCycle=beats<4*o.loopBars ? std::max(4,beats/2) : beats;
    const auto room=30*rate-original-tail;
    const int reach=donorReach(g,maxCycle,room);
    const auto base=donor(x,g,reach,beats,room,maxCycle);
    if (!base.beats) throw std::runtime_error("No stable instrumental phrase");
    const int history=std::max(0,-frame(g.at(-reach)));
    const int start=frame(p.start);
    if (history>start) throw std::runtime_error("Incomplete instrumental history");
    Audio prior(src.begin()+start-history,src.begin()+start);
    prior.insert(prior.end(),a.begin(),a.begin()+original+tail);
    prior.resize(std::max(size,int(prior.size())));
    b.resize(prior.size());
    o.lineTimings="[[],[],"+std::to_string(size/(rate/50))+",[],"+std::to_string(history)+"]";
    Parts first,second;
    if (!separatePair(prior,b,center,beat,first,second,o,{},history))
        throw std::runtime_error(o.fallback ? o.fallback : "No isolated loop stems");
    // Replay only the donor that passed the full render on this stem window.
    struct Selection { QByteArray key; int beats=0,shift=0; Donors choice; };
    static thread_local Selection memo;
    const auto &key=StemMemo::current().key;
    const bool retime=o.retime.drums>=0.;
    if (retime && (key.isEmpty() || memo.key!=key || memo.beats!=beats ||
                   !o.retime.matches(g.at(memo.choice.kit.beats ? beats/2 : 0),finish)))
        throw std::runtime_error("Loop donor window changed");
    const Bed left(prior,first);
    std::vector<Bar> available;
    if (!retime) available=sourceBars(g,history,reach,left.kit,left.music,first.voice,x,o);
    first.voice.erase(first.voice.begin(),first.voice.begin()+history);
    first.voice.resize(size);
    b.resize(size);
    if (frame(o.leadSwap+.06)>original+tail || o.vocalIn>finish-2*beat)
        throw std::runtime_error("Vocal outside instrumental section");
    const reply::Track singer(b,second.voice,size/reply::tick);
    const reply::Track leaving(a,first.voice,(original+tail)/reply::tick);
    auto release=phrasing(leaving,o.leadSwap,beat,double(original+tail)/rate,true,o.phraseFlags&1);
    if (std::abs(o.leadSwap-.5*(release.start+release.finish))>.01) o.phraseFlags&=~1;
    o.leadSwap=.5*(release.start+release.finish);
    if (o.leadSwap>o.vocalIn) {
        o.vocalIn=o.leadSwap;
        o.phraseFlags&=~2;
    }
    auto lead=phrasing(singer,o.vocalIn,beat,finish-1.5*beat,false,o.phraseFlags&2);
    if (std::abs(o.vocalIn-.5*(lead.start+lead.finish))>.01) o.phraseFlags&=~2;
    o.vocalIn=.5*(lead.start+lead.finish);
    const auto incoming=incomingLead(second.voice,o.vocalIn,o.leadSwap,beat,.1,finish,true,o.phraseFlags&2);
    if (lead.finish-lead.start<=.106 ||
        (incoming.sustained && incoming.finish-incoming.start>lead.finish-lead.start)) lead=incoming;
    release=outgoingLead(first.voice,second.voice,release,lead,o.vocalIn,beat,.1,double(original+tail)/rate);
    if (lead.finish>=finish-beat) throw std::runtime_error("Too little vocal runway");
    const double from=std::max(center,lead.finish);
    double sung=0;
    for (const auto &line:singer.lines) if (line.clear())
        sung+=std::max(0.,std::min(finish,line.release())-std::max(from,line.onset()));
    if (sung<1.5*beat || leadRms(second.voice,from,finish)<.012)
        throw std::runtime_error("No clear incoming vocal over loop");
    o.outgoingVoiceMeasured=std::any_of(leaving.lines.begin(),leaving.lines.end(),
        [&](const auto &line){return line.clear() && line.onset()<o.leadSwap;});

    const Bed right(b,second);
    const auto nativeKit=[&] {
        for (int j=0;j<beats;j+=4)
            if (leadRms(right.kit,g.at(j),g.at(j+4))<.018) return false;
        return true;
    }();
    Window reserve;
    Donors selected{base,base};
    if (retime) selected=memo.choice;
    else if (int(available.size())*4==reach)
        selected=chooseDonors(available,targets(g,beats,right.kit,second,lead,&right.music,&b),
                              left.kit,left.music,base,maxCycle,friction,nativeKit,&reserve);
    else throw std::runtime_error("Incomplete instrumental bars");
    if ((!selected.kit.beats && !nativeKit) || !selected.music.beats)
        throw std::runtime_error("No clean drum and backing combination");
    const auto audition=[&](const Donors &choice) {
        const bool newKit=!choice.kit.beats;
        auto kit=newKit ? Audio(stop-begin) :
            repeat(left.kit,g,choice.kit.beats,beats,fit,history,choice.kit.offset);
        auto music=repeat(left.music,g,choice.music.beats,beats,fit,history,choice.music.offset);
        for (int j=0;j<beats;j+=4) {
            const double start=g.at(j)-g.at(0), end=g.at(j+4)-g.at(0);
            if ((!newKit && leadRms(kit,start,end)<.012) || leadRms(music,start,end)<.010)
                throw std::runtime_error("Thin instrumental bar");
        }
        if (!newKit) matchPart(kit,right.kit,begin,beat);
        matchPart(music,right.music,begin,beat);
        const double share=backingShare(music,right.music,begin,beat,lead.finish-center);
        double drumsAt=g.at(newKit ? 0 : beats/2), musicStart=finish-2.*beat;
        const double musicAt=finish;
        double timingGain=0.;
        if (o.retime.matches(drumsAt,musicAt)) {
            const double kitGain=newKit ? 0. : waveform::loopFader(kit,right.kit,begin,drumsAt,beat,true,o);
            const double bedGain=waveform::loopFader(music,right.music,begin,musicStart,beat,false,o,share);
            timingGain=std::max(kitGain,bedGain);
        }
        const auto toneAngle=[&](double t) {
            const double early=share*ease((t-center)/beat);
            return std::lerp(early,1.,ease((t-musicStart)/(musicAt-musicStart)))*std::numbers::pi/2;
        };
        Audio u(size),v(size),backing(size),voice=second.voice;
        for (int i=begin;i<stop;++i) {
            const auto low=upper(b[i],second.voice[i],right.kit[i],right.music[i]);
            const double angle=toneAngle(double(i)/rate);
            const auto bed=combine(music[i-begin],std::cos(angle),right.music[i],std::sin(angle));
            backing[i]=combine(bed,1.,low,1.);
        }
        const int shift=tuneLine(voice,backing,singer,std::max(from,lead.finish),musicAt-beat,
                                 o.budgetMs-o.stemMs-800,friction);
        if (retime && shift!=memo.shift) throw std::runtime_error("Loop vocal tuning changed");
        const auto curve=[&](double t)->Envelope {
            if (t<.1) return {{1,1,1,1},{0,0,0,0},0};
            if (t*rate>=stop) return {{0,0,0,0},{1,1,1,1},0};
            const double sub=ease(1.+(t-g.at(0))/.038)*std::numbers::pi/2;
            const double drum=newKit ? sub : ease(.5+(t-drumsAt)/(1.5*beat))*std::numbers::pi/2;
            const double tone=toneAngle(t);
            return {{std::cos(drum),std::cos(tone),std::cos(sub),release.fall(t)},
                    {std::sin(drum),std::sin(tone),std::sin(sub),lead.gain(t)},0};
        };
        for (int i=0;i<size;++i) {
            const double t=double(i)/rate;
            if (t<.1) {u[i]=a[i];continue;}
            if (i>=stop) {v[i]=b[i];continue;}
            const auto f=curve(t);
            const auto oldLow=i<begin ? upper(a[i],first.voice[i],left.kit[history+i],left.music[history+i]) : Stereo{};
            const auto newLow=upper(b[i],second.voice[i],right.kit[i],right.music[i]);
            const auto top=combine(i<begin?left.kit[history+i]:kit[i-begin],f.left.rhythm,
                                   i<begin?left.music[history+i]:music[i-begin],f.left.tone);
            const auto bottom=combine(right.kit[i],f.right.rhythm,right.music[i],f.right.tone);
            u[i]=combine(top,1.,combine(oldLow,f.left.bass,first.voice[i],f.left.lead),1.);
            v[i]=combine(bottom,1.,combine(newLow,f.right.bass,voice[i],f.right.lead),1.);
        }
        double rhythm=similarity;
        if (rhythm<.49) {
            rhythm=kitMatch(g,left.kit,history,right.kit,kit,newKit);
            if (rhythm<.65) throw std::runtime_error("Isolated drum patterns differ");
        }
        Sustain sustain{center,finish,rhythm,.5};
        if (!sustain.compatible(u,v,beat,friction) || sustain.compatibility<.65) throw std::runtime_error("Loop harmony conflict");
        Meter meter;
        DeckDiagram diagram;
        Together together;
        double excess=0;
        const int step=rate/50;
        const double columns=double(DeckDiagram::count)/size;
        Audio output(size);
        std::vector<Balance> levels(1);
        const double onset=std::min({center-.04,lead.start,release.start});
        const double limitFrom=std::max(.1,onset-.08);
        for (int base=0;base<size;base+=step) {
            const double t=double(base+step)/rate;
            const double amount=ease(1.+(t-center)/beat)*ease((finish-t)/beat);
            auto gain=balance(a,b,u,v,base+step,beat,0.,center,amount,true);
            gain.a=std::min(1.3,gain.a);
            const double cushion=std::lerp(1.,headroom(a,b,u,v,base+step,gain,center,beat),
                                           ease((t-limitFrom)/beat)*ease((finish-t)/beat));
            gain.a*=cushion;
            gain.b*=cushion;
            levels.push_back(gain);
        }
        smoothLeadBalance(levels,release.start,release.finish,&Balance::a);
        smoothLeadBalance(levels,lead.start,lead.finish,&Balance::b);
        reserveHeadroom(levels,u,v,limitFrom,finish,[](double){return 1.;});
        for (int base=0;base<size;base+=step) {
            const auto previous=levels[base/step], gain=levels[base/step+1];
            for (int i=base;i<std::min(base+step,size);++i) {
                const double q=double(i-base)/step;
                const double ga=std::lerp(previous.a,gain.a,q), gb=std::lerp(previous.b,gain.b,q);
                const auto z=combine(u[i],ga,v[i],gb);
                const double peak=std::max(std::abs(z.left),std::abs(z.right));
                const double time=double(i)/rate;
                const double weight=ease((time-limitFrom)/.06)*ease((finish+.12-time)/.12);
                const double scale=limit(peak,weight);
                if (peak>1.) excess+=weight*(peak-1.)*(peak-1.);
                output[i]=combine(z,scale,{},0.);
                meter.record(diagram,columns,i,2*power(u[i])*ga*ga*scale*scale,2*power(v[i])*gb*gb*scale*scale);
                if (!meter.frames && i<stop) together.add(((i+.5)/rate-center-.05)/beat,meter.run>0);
            }
        }
        PairFit pair;
        pair.rhythm=std::min(x.certainty,y.certainty);
        pair.similarity=similarity;
        auto trial=judge({Method::Exchange,"stem_exchange",double(beats)},pair,a,b,output,
                         center,beat,excess,center,finish);
        if (trial.level>.25 || trial.bass>.23) throw std::runtime_error("Loop energy mismatch");
        if (trial.stress>.045) throw std::runtime_error("Loop peak overload");
        if (together.total*.1<(finish-center)*.52 || together.longest*.1+.1<8*beat || together.run(beat)<8)
            throw std::runtime_error("Insufficient audible overlap");
        trial.total=o.total=meter.total*.1;
        trial.longest=o.longest=meter.longest*.1;
        trial.locked=together.total*.1;
        trial.lockedRun=together.longest*.1;
        trial.shared=together.run(beat);
        trial.musicFadeStart=musicStart;
        trial.timingGain=timingGain;
        trial.drumsAt=o.drumsAt=drumsAt;
        trial.musicAt=o.musicAt=musicAt;
        trial.interludeFrom=g.at(0);
        trial.interludeTo=finish;
        trial.interludeBeats=trial.loopBeats=beats;
        trial.cycleBeats=choice.music.beats;
        trial.kitCycleBeats=choice.kit.beats;
        trial.kitOffsetBeats=choice.kit.offset;
        trial.musicOffsetBeats=choice.music.offset;
        trial.donorOptions=choice.options;
        trial.donorGain=choice.gain;
        trial.vocalShift=shift;
        o.diagram=diagram;
        roll::automation(o,size,curve);
        roll::activity(o,size,[&](int i) {
            roll::Frame old{},next{right.kit[i],upper(b[i],second.voice[i],right.kit[i],right.music[i]),
                                   right.music[i],voice[i]};
            if (i<begin) {
                const auto d=left.kit[history+i], m=left.music[history+i];
                old={d,upper(a[i],first.voice[i],d,m),m,first.voice[i]};
            } else if (i<stop) old={kit[i-begin],Stereo{},music[i-begin],first.voice[i]};
            return roll::Decks{old,next};
        });
        o.stemMix=true;
        o.stemAffinity=sustain.compatibility;
        o.exchange=center;
        structure::assess(o,p,x,y,a,b,first.voice,voice,newKit ? left.kit : kit,music,begin,
                          right.kit,center,beat,cue,nullptr,nullptr,0,newKit ? history : -1);
        o.audibleAt=std::min(center-.038,lead.start);
        o.trials={trial};
        o.winner=0;
        if (o.measureTiming) measureLeads(o,first.voice,voice,output,release,[&](double t) {
            return leadLevels(levels,t*rate/step,release.fall(t),lead.gain(t));
        });
        if (!retime) memo={key,beats,shift,choice};
        return output;
    };
    if (retime) return audition(selected);
    std::vector<Donors> attempts{selected};
    // Try the next rhythm section intact if a repeated kit leaves a gap.
    if (nativeKit && selected.kit.beats) {
        auto backing=selected;
        backing.kit={};
        attempts.push_back(backing);
    }
    if (reserve.beats && reserve!=selected.music)
        attempts.push_back({selected.kit,reserve,selected.options});
    if (selected.safeBase && selected.gain>0. && (selected.kit!=base || reserve!=base))
        attempts.push_back({base,base,selected.options});
    for (int i=0;i+1<int(attempts.size());++i) {
        try { return audition(attempts[i]); }
        catch (const std::runtime_error &) {
            // The final waveform can expose a weak donor or a clashing lead.
        }
    }
    return audition(attempts.back());
}
} // namespace limusic::layers::loop
