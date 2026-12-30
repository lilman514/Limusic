// SPDX-License-Identifier: AGPL-3.0-or-later
// Mix supplied test stems in memory. Optionally export the UI data, never the PCM.
#include "dj_outro.h"
#include "dj_drive.h"
#include "dj_house.h"
#include "dj_drums.h"
#include "dj_layers.h"
#include "dj_vocal_bridge.h"
#include "dj_fit.h"
#include "dj_approach.h"
#include "dj_sections.h"
#include "dj_report.h"
#include "check_melody.h"
#include "check_locked_exchange.h"
#include "check_stem_schedule.h"
#include "check_unlocked_exchange.h"
#include "check_remix_sections.h"
#include "check_vocal_exit.h"
#include <QJsonDocument>
#include <QFile>
#include <cstdio>
#include <cstdlib>
namespace {
using namespace limusic;
using namespace limusic::layers;
void require(bool ok, const char *message) {
    if (ok) return;
    std::fprintf(stderr,"FAIL %s\n",message);
    std::exit(1);
}

struct Decks {
    Audio a = Audio(10*rate), b=a;
    Parts first{a,a,a}, second=first;
    Blend plan;
    Edge edge;
    Overlap report;
    Decks(bool vocals) {
        plan.duration=plan.leftSpan=plan.rightSpan=10.;
        plan.beats=20;
        plan.bpm=120;
        plan.swap=true;
        plan.bassSwap=5.;
        edge.rms=.14;
        report.leadSwap=vocals ? 5.70 : 5.;
        report.vocalIn=vocals ? 5.95 : 5.;
        report.phraseFlags=3;
        report.outgoingOrigin=112.;
        report.wordplay.push_back({114.,8.35,2.});
        for (int i=0;i<int(a.size());++i) {
            const double t=double(i)/rate;
            const float x=.22f*float(std::sin(.032*i)), y=(!vocals && t<4.) ? .04f*float(std::sin(.096*i)) : .21f*float(std::sin(.064*i));
            const float u=vocals && (t<2. || (t>=3.6 && t<5.5)) ? .145f*float(std::sin(.128*i)) : 0;
            const float v=vocals && ((t>=2.35 && t<3.15) || (t>=6.3 && t<9.)) ? .14f*float(std::sin(.256*i)) : 0;
            first.voice[i]={u,u};
            second.voice[i]={v,v};
            first.drums[i]={.39f*x,.39f*x};
            second.drums[i]={.38f*y,.38f*y};
            a[i]={x+u,x+u};
            b[i]={y+v,y+v};
        }
    }

    QJsonObject run(bool reject=false) {
        const auto dissonance=[reject](const Slice &,const Slice &){ return reject?.48:0.; };
        mix(a,b,first,second,true,edge,edge,plan,0,6*rate,0.,dissonance,report,fit);
        QJsonObject json{{"targetBpm",120.},{"duration",10.}};
        reportMethod(json,{{"measureTiming",true}},report,plan,0.);
        for (auto s:a) require(std::abs(s.left)<=1.f && std::abs(s.right)<=1.f,"bad samples");
        return json;
    }
    // Measure one test tone in the rendered output.
    double measure(double from,double to,double phaseStep=.256) const {
        double value=0;
        for (int i=int(from*rate);i<int(to*rate);++i) value+=a[i].left*std::sin(phaseStep*i);
        return 2*value/((to-from)*rate);
    }
};

void unclockedBridge() {
    Audio a(4*rate), b=a;
    Parts first{a,a,a}, second=first;
    for (int i=0; i<int(a.size()); ++i) {
        const double t=double(i)/rate;
        const double phase=2.*std::numbers::pi*t;
        const float voice=t<2.5 ? .14f*float(std::sin(440.*phase)) : 0.f;
        const float bed=.18f*float(std::cos(440.*phase));
        const float low=.075f*float(std::sin(100.*phase));
        const float attack=t>=1.5 && t<1.54 ? .28f*float(std::sin(1125.*phase)) : 0.f;
        first.voice[i]={voice,voice};
        first.bass[i]=second.bass[i]={low,low};
        second.drums[i]={attack,attack};
        a[i]={voice+low-bed,voice+low-bed};
        b[i]={low+bed+attack,low+bed+attack};
    }
    Overlap report;
    report.leadSwap=report.vocalIn=2.62;
    report.phraseFlags=3;
    auto mixed=a;
    const auto run=[&](double clash) {
        return bridge::render(mixed,b,first,second,2.,.5,report,
                              [clash](const Slice &,const Slice &) {return clash;});
    };
    report.phraseFlags=1;
    require(!run(0.),"bridge without incoming gap");
    report.phraseFlags=3;
    require(!run(.6),"bridge with harmonic clash");
    report.leadSwap=report.vocalIn=2.1;
    require(!run(0.),"bridge cut a held vocal");
    report.leadSwap=report.vocalIn=2.62;
    auto kit=second.drums;
    std::fill(second.drums.begin(),second.drums.end(),Stereo{});
    require(!run(0.),"bridge without incoming attack");
    second.drums.swap(kit);
    require(report.winner<0 && !report.stemMix && report.trials.empty(),"failed bridge reported a mix");
    for (int i=0; i<int(a.size()); ++i)
        require(mixed[i].left==a[i].left && mixed[i].right==a[i].right,"failed bridge changed audio");
    require(run(0.),"compatible vocal bridge rejected");
    require(report.stemMix && report.winner==0 && report.total>=.9 && report.longest>=.9 &&
            report.exchange==1.5 && report.trials[0].locked==0. && report.trials[0].beats==0.,
            "bad unclocked bridge measurement");
    for (int i=0; i<int(a.size()); ++i) {
        if (i<rate || i>=3*rate) {
            const auto &dry=i<rate ? a[i] : b[i];
            require(mixed[i].left==dry.left && mixed[i].right==dry.right,"bridge changed a dry boundary");
        } else if (i>=rate*3/2 && i<rate*5/2) {
            require(std::abs(mixed[i].left-b[i].left-first.voice[i].left)<1.e-6,
                    "bridge lost the vocal or retained the outgoing backing");
        }
    }
}

void vocalFade() {
    Audio voice(5*rate,{.075f,.075f});
    for (const double beat : {.30,.45,.75}) {
        for (const double room : {.08,1.}) {
            const auto held=incomingLead(voice,2.,2.,beat,.1,2.+room,true,false);
            require(held.sustained && held.start>=1.75 && held.finish<=2.+room &&
                    held.gain(held.finish)==1. && held.gain(held.start)==0., "wrong sustained vocal bounds");
            double previous=0;
            for (int k=-500;k<=500;++k) {
                const double t=2.+k*.001, level=held.gain(t);
                require(level>=previous && level<=1. && level-held.gain(t-.02)<.17,
                        "incoming vocal gain jumped");
                previous=level;
            }
        }
    }
    // Preserve a real first syllable even if the separator flags were uncertain.
    std::fill(voice.begin(),voice.begin()+2*rate,Stereo{});
    const auto attack=incomingLead(voice,2.,1.95,.4,.1,3.,true,false);
    require(!attack.sustained && attack.gain(2.)==1. && attack.gain(1.92)==0.,
            "new syllable softened");
    const auto rest=incomingLead(voice,1.,1.,.4,.1,3.,true,true);
    require(!rest.sustained && rest.gain(.98)==0. && rest.gain(1.02)==1.,
            "quiet phrase boundary moved");
}

void activeLead() {
    Decks d(true);
    d.report.wordplay.clear();
    d.report.measureTiming=true;
    d.report.phraseFlags=0;
    d.report.leadSwap=d.report.vocalIn=5.95;
    for (int i=4*rate;i<7*rate;++i) {
        const float v=.14f*float(std::sin(.256*i));
        const float diff=v-d.second.voice[i].left;
        d.b[i]={d.b[i].left+diff,d.b[i].right+diff};
        d.second.voice[i]={v,v};
    }
    const int keep=613*rate/100;
    d.a.resize(keep);
    d.b.resize(keep);
    d.plan.duration=d.plan.leftSpan=d.plan.rightSpan=6.;
    d.plan.beats=12;
    const auto json=d.run();
    require(json["leadLevelAtCue"].toDouble()>.07 && json["leadRise20ms"].toDouble()<.25 &&
            d.measure(5.91,5.97)>.02 && d.measure(6.04,6.12)>.115,
            "rendered voice has a late step or never reaches unity");
    for (int k=keep-rate*8/100;k<keep;++k)
        require(d.a[k].left==d.b[k].left && d.a[k].right==d.b[k].right, "last 80 ms must stay dry");
}

void lateGate() {
    Decks d(true);
    d.report.wordplay.clear();
    d.plan.duration=d.plan.leftSpan=d.plan.rightSpan=6.;
    d.plan.beats=12;
    const int keep=613*rate/100;
    d.second.dryTail.assign(d.b.begin()+keep,d.b.begin()+9*rate);
    d.a.resize(keep);
    d.b.resize(keep);
    const auto end=d.b.back();
    const auto info=d.run();
    require(info["mixMethod"].toString()=="vocal_reply" && info["lyricLink"].toInt(-1)==0,
            "late incoming phrase never reached the unassisted reply trial");
    require(d.measure(2.42,3.05)>.065 && std::abs(d.measure(3.65,5.1))<.001,
            "unexpected audible reply window");
    require(d.a.size()==keep && d.a.back().left==end.left && d.a.back().right==end.right,
            "evidence extended the render or changed the dry resume");
}

void remixChecks() {
    Decks d(true);
    Sustain span;
    span.start=.1;
    span.finish=9.9;
    const auto pitch=[](const Slice &,const Slice &) {return 0.;};
    Remix vocal;
    vocal.kind=Arrangement::Vocal;
    for (int i=0;i<int(d.a.size());++i) {
        const float s=.14f*float(std::sin(2.*std::numbers::pi*440*i/rate));
        d.a[i]={s+d.first.voice[i].left,s+d.first.voice[i].right};
        d.first.drums[i]={};
        const double t=double(i)/rate;
        if (t>=2.35 && t<3.15) d.b[i]=d.second.voice[i]={s,s};
    }
    auto test=[&](auto dissonance) {
        Remix plan;
        plan.kind=Arrangement::Vocal;
        if (!plan.vocal(d.a,d.b,d.first,d.second,d.first.drums,span,6.,5.7,5.95,.5,dissonance)) return false;
        vocal=plan;
        return true;
    };
    require(test(pitch) && vocal.from>2.3 && vocal.to<3.2,"compatible line over backing rejected");
    Envelope g{{1,1,1,1},{.45,.22,0,0},1};
    vocal.apply(g,2.6,.5,0.);
    require(g.right.lead==1. && g.left.tone==1. && g.right.bass==0.,"vocal swap moved the bass or backing");
    require(!test([](const Slice &,const Slice &) {return .6;}),"dissonant phrase accepted");
    d.first.voice=d.second.voice;
    require(!test(pitch),"second singer interrupted an active lyric");
    // A sustained lead can stay up while the backing changes underneath it.
    for (int i=0;i<int(d.a.size());++i) {
        const float s=.14f*float(std::sin(2.*std::numbers::pi*440*i/rate));
        d.a[i]=d.first.voice[i]={s,s};
        d.b[i]={s,s};
        d.second.voice[i]=d.second.drums[i]=d.second.bass[i]={};
    }
    Remix carry;
    carry.kind=Arrangement::Vocal;
    require(carry.carry(d.a,d.b,d.first,d.second,d.second.drums,span,d.plan,5.,6.,5.7,5.95,.5,pitch),
            "missing next backing under outgoing vocal");
    Envelope held{{.8,.9,1,1},{.5,.2,0,0},1};
    carry.apply(held,.5*(carry.from+carry.to),.5,0.);
    require(held.right.tone>.95 && held.left.tone<.25 && held.left.lead==1 && held.right.lead==0 &&
            held.left.bass==1 && held.right.bass==0,"backing change moved the singer or bass");
    carry.publish(d.report);
    require(d.report.remixOutgoing && d.report.remixTo<=5.,"wrong backing preview range");
    Exchange swap;
    swap.drums=3.;
    swap.music=6.;
    Remix kit;
    kit.kind=Arrangement::Percussion;
    require(!kit.relay(d.first.drums,d.second.drums,d.plan,span,swap,5.,.5),"empty percussion");
    for (int i=0;i<int(d.a.size());++i) {
        const float y=(i%(rate/2)<rate/12?.18f:.04f)*float(std::sin(.4*i));
        d.second.drums[i]=d.first.drums[i]={y,y};
    }
    require(kit.relay(d.first.drums,d.second.drums,d.plan,span,swap,5.,.5) &&
            kit.from==1. && kit.to==2.,"missing B then A percussion");
    auto envelope=[&](double t) {
        Envelope e{{.8,.6,1,1},{.4,.3,0,0},1};
        kit.apply(e,t,.5,0.);
        require(e.left.bass==1. && e.right.bass==0. && e.right.lead==0.,"percussion changed sub or voice");
        return e.right.rhythm;
    };
    require(envelope(1.5)>.85 && envelope(2.25)<.15 && envelope(3.)==.4,"no audible percussion return");
    kit.publish(d.report);
    require(d.report.previewFrom==1. && d.report.remixFrom<0,"percussion markers");
    vocal.publish(d.report);
    require(d.report.previewFrom<0 && d.report.remixFrom>0,"stale percussion marker");
    Remix{}.publish(d.report);
    require(d.report.previewFrom<0 && d.report.remixFrom<0,"stale remix marker");
}
void remixSelection() {
    const auto prepare=[](Decks &d) {
        d.report.wordplay.clear();
        d.edge.period=.5;
        d.edge.certainty=.95;
        d.edge.slices.resize(160,{0,1.,.7});
        for (int k=0;k<32;++k) d.edge.drums.push_back({k*.5,{.24,.10,.18},.5});
    };
    Decks d(true);
    prepare(d);
    const auto info=d.run();
    require(info["mixMethod"].toString()=="live_remix","expected a live remix");
    const auto diagram=info["mixDiagram"].toObject();
    require(checkStemRoll(diagram),"incorrect stem levels or faders");
    require(std::abs(diagram["remixFrom"].toDouble()-2.35)<.03 &&
            std::abs(diagram["remixTo"].toDouble()-3.15)<.03 &&
            diagram["remixFrom"]==info["remixFrom"] && diagram["remixTo"]==info["remixTo"] &&
            !diagram.contains("previewFrom") && !diagram.contains("replyFrom"),"wrong live remix markers");
    require(d.measure(2.42,3.05)>.065 && d.measure(2.42,3.05,.032)>.08 &&
            std::abs(d.measure(3.65,5.1))<.001 && d.measure(3.65,5.1,.128)>.08 &&
            d.measure(7.,8.)>.10,"missing backing or misplaced live vocal");

    // Distinct carriers let us measure each kit independently in the final sum.
    Decks h(false);
    prepare(h);
    for (int i=0;i<int(h.a.size());++i) {
        const float pulse=(i%(rate/2))<rate/12 ? .22f : .08f;
        const float x=pulse*float(std::sin(.4*i)), y=pulse*float(std::sin(.5*i));
        h.first.drums[i]={x,x};
        h.second.drums[i]={y,y};
        const float u=x+.18f*float(std::sin(.032*i)), v=y+.18f*float(std::sin(.064*i));
        h.a[i]={u,u};
        h.b[i]={v,v};
    }
    const auto relay=h.run();
    require(relay["mixMethod"].toString()=="percussion_relay","expected percussion relay");
    const auto preview=relay["mixDiagram"].toObject();
    require(preview["previewFrom"].toDouble()==1. && preview["previewTo"].toDouble()==2. &&
            preview["drumsAt"].toDouble()==3. && preview["exchange"].toDouble()==5. &&
            !preview.contains("remixFrom") && !preview.contains("replyFrom"),"wrong relay markers");
    require(h.measure(1.15,1.9,.5)>1.5*h.measure(1.15,1.9,.4) &&
            h.measure(2.1,2.65,.4)>2.*h.measure(2.1,2.65,.5) && h.measure(3.2,4.,.5)>.05,
            "missing kit preview, answer or takeover");
}

void earlierBars() {
    for (const double da : {60./164,60./160,60./156}) {
        constexpr double db=60./160, x=25., y=24.;
        Edge a,b;
        a.period=da; b.period=db;
        a.rms=b.rms=.16;
        a.certainty=b.certainty=.92;
        a.slices.resize(350,{0,1,.7});
        b.slices=a.slices;
        for (int i=-32;i<32;++i) {
            a.drums.push_back({x+i*da,{.26,.10,.20},.5});
            b.drums.push_back({y+i*db,{.26,.10,.20},.5});
        }
        const auto base=drop::bracket(x,y,da,db,8,8);
        const auto test=[&]() {
            struct Risk { double voice=0, pitch=0, energy=0; };
            return drop::runway(a,b,base,36.,x,da,db,{.16,.11},
                                [](Blend &,const Edge &,const Edge &,double,double){ return Risk{}; });
        };
        const auto longer=test();
        const int before=longer.beats-8;
        require(longer.beats==32 && std::abs(longer.start+before*da-x)<1./rate,"missed outgoing downbeat");
        require(std::abs(longer.cue+longer.duration-longer.rightSpan+before*db-y)<2./rate &&
                std::abs(longer.cue+longer.duration-base.cue-base.duration)<1./rate,"changed drop or dry return");
        require(std::abs(tempo::fraction(longer,longer.bassSwap)*longer.beats-before)<.001,"shifted ramp");
        for (int cut : {0,4,8,12,16}) {
            const double earliest=longer.start+(cut-1)*da;
            const auto trimmed=drop::inTime(longer,da,db,earliest);
            require(trimmed.beats==longer.beats-cut && trimmed.start>=earliest,"missed late preparation");
            require(std::abs(trimmed.start+(before-cut)*da-x)<2./rate &&
                    std::abs(trimmed.cue+trimmed.duration-base.cue-base.duration)<1./rate &&
                    std::abs(tempo::fraction(trimmed,trimmed.bassSwap)*trimmed.beats-before+cut)<.001,
                    "late preparation moved a downbeat or the dry return");
        }
        require(drop::inTime(longer,da,db,x).beats==base.beats,"late seek shortened the base plan");
        Overlap full, other;
        full.trials.push_back({"drum_bridge",8,.4,.04,.02,.01});
        full.trials[0].locked=1.2;
        full.trials[0].lockedRun=.8;
        full.winner=0;
        full.stemMix=true;
        full.leadSwap=longer.bassSwap;
        full.vocalIn=full.leadSwap;
        full.phraseFlags=1;
        other=full;
        other.leadSwap=other.vocalIn=base.bassSwap;
        other.trials[0].score=.2;
        require(!drop::stronger(longer,full,base,other),"unearned short retry");
        other.trials[0].lockedRun=1.2;
        require(drop::stronger(longer,full,base,other),"missed better original handoff");
        other.phraseFlags=0;
        require(!drop::stronger(longer,full,base,other),"lost a measured vocal gap");
        other.phraseFlags=1;
        other.leadSwap-=.3;
        require(!drop::stronger(longer,full,base,other),"early vocal cut on retry");
        other.leadSwap=base.bassSwap;
        other.trials[0].stress=.11;
        require(!drop::stronger(longer,full,base,other),"clipping on retry");
        for (auto &v:b.slices) v.energy=0;
        require(test().beats==base.beats,"silence extended the clock");
    }
}

void melodicEntry() {
    Edge a;
    a.rms=.16;
    a.period=60./128.;
    a.last=30.;
    a.bass=a.certainty=.82;
    a.slices.resize(241,{0,1,.82});
    Edge b=a;
    for (int k=0;k<64;++k) {
        a.attacks.push_back({a.period*k,1.});
        if (k>=12) b.attacks.push_back({b.period*k,1.});
    }
    struct Lead { bool present(const Slice &s) const { return s.voice>.32; } };
    struct Penalty { double voice=0,pitch=0,energy=0; };
    const auto solve=[&] {
        return pickup::earlier<Lead>(a,b,30.,6.,.5,[](Blend &,const Edge &,const Edge &,double,double) {
            return Penalty{};
        },0.);
    };
    require(!solve().beats,"unexpected early pulse");
    a.melodic=true;
    const auto plan=solve();
    require(plan.beats==8 && pickup::earlyEnough(plan,30.) && plan.bassSwap>=12*b.period-.001,
            "missed later clocked entry");
    b.slices[6].voice=1.;
    require(!solve().beats,"buried vocal intro");
    b.slices[6].voice=0.;
    a.certainty=.60;
    require(!solve().beats,"unverified melodic clock");
}

void verify(bool vocal, const char *output) {
    Decks d(vocal);
    auto json=d.run();
    const auto name=vocal?"vocal_reply":"hook_tease";
    std::printf("%s picked %s, %.2f to %.2f, overlap %.2f\n",name,
        json["mixMethod"].toString().toLatin1().constData(),d.report.replyFrom,d.report.replyTo,d.report.total);
    if (json["mixMethod"].toString()!=name)
        std::fprintf(stderr,"%s\n",QJsonDocument(json["mixTrials"].toArray()).toJson(QJsonDocument::Compact).constData());
    require(json["mixMethod"].toString()==name,"expected an audible insert");
    const auto diagram=json["mixDiagram"].toObject();
    require(diagram["replyFrom"]==json["replyFrom"] && diagram["replyTo"]==json["replyTo"],"UI positions");
    require(diagram["lyricLink"].toInt()==(vocal?2:0),"incorrect lyric match");
    require(json["baseMethod"].isString() && !json["baseMethod"].toString().isEmpty(),"missing base");
    if (vocal) {
        require(d.measure(2.42,3.05)>.065,"reply inaudible");
        require(std::abs(d.measure(3.65,5.1))<.001,"reply leaked over return");
        require(d.measure(7.,8.)>.10,"final singer muted");
    } else {
        require(d.report.replyFrom==1. && d.report.replyTo==3. && d.report.replySource==5.,"off grid");
    }
    if (output) {
        json["mixStyle"]=vocal?"Question & answer":"Hook tease";
        QFile file(QString::fromLocal8Bit(output));
        require(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(json).toJson())>0,"diagram export");
    }
}
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    {
        Edge edge;
        edge.last=42.; edge.dropLimit=22.; edge.rms=.16;
        edge.slices.resize(336);
        for (auto &s:edge.slices) { s.energy=1.; s.bass=.7; }
        for (int i=0; i<112; ++i) edge.drums.push_back({.375*i,{.28,.1,.1},.45});
        auto exit=edge, entry=edge;
        sections::detect(exit,true);
        sections::detect(entry,false);
        const auto probe=[](auto &&...){struct Risk { double pitch=0.,voice=0.,energy=0.; }; return Risk{};};
        const auto local=sections::match(exit,entry,Blend{.start=35.},42.,probe);
        require(local.beats>=8 && std::abs(local.bpm-160.)<.01,"local beat grid lost");
        edge.period=.5; edge.certainty=.91;
        sections::detect(edge,false);
        require(edge.phrases.empty(),"conflicting pulse overrode strong tempo");
    }
    unclockedBridge(); checkMelody(require);
    checkStemSchedule(require);
    for (int n:{-2,0,1}) require(checkMashup(true,n) && checkMashup(false,n),"vocal mashup");
    require(checkTune() && checkTrade() && checkInterlude() && checkLoop(),"pitch, tempo and alternating parts");
    require(checkWaveform() && checkPhrase() && checkBridgeFallback(),"stereo stem and phrase entry timing");
    require(checkUnlockedExchange(),"unclocked exchange");
    require(checkLockedExchange(),"locked exchange drum handoff and balance");
    earlierBars();
    remixChecks(); remixSelection();
    melodicEntry();
    vocalFade(); activeLead();
    checkVocalExit<Decks>(require);
    lateGate();
    verify(true,argc>1?argv[1]:nullptr); verify(false,argc>2?argv[2]:nullptr);
    Decks hits(false);
    for (int i=0; i<int(hits.b.size()); ++i) {
        const float burst=(i % (rate/2))<rate/6 ? .25f : .085f;
        const float y=burst*float(std::sin(.132*i));
        if (i>=4*rate) hits.b[i]={y,y};
        hits.second.drums[i]=hits.b[i];
    }
    auto drums=hits.run();
    require(drums["mixMethod"].toString()=="drum_tease","missing percussion preview");
    require(drums["lyricLink"].toInt()==0,"percussion cannot claim wordplay");
    Decks clash(true);
    require(!clash.run(true).contains("replyFrom"),"forced collision");
    Decks late(true);
    late.report.wordplay[0][1]+=.40;
    require(late.run()["lyricLink"].toInt(-1)==0,"misleading lyrics");
    Decks mapped(true);
    mapped.plan.leftSpan=9.;
    mapped.plan.rightSpan=11.;
    mapped.report.wordplay[0]={114.,8.585,1.};
    require(wordMatch(mapped.report,mapped.plan,6*rate,2.,2.,2.35)==1,"pickup mapping");
    mapped.plan.tempoRamp=true;
    mapped.report.wordplay[0]={113.8,8.2,2.};
    require(wordMatch(mapped.report,mapped.plan,6*rate,0.,tempo::time(.20,9.,11.),tempo::time(.20,9.,11.))==2,
            "tempo ramp mapping");
    std::puts("PASS live remix, percussion relay, vocal answer, return, previews, harmony veto and source mapping");
}
