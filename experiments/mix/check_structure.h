// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_structure.h"
#include "dj_report.h"

inline bool checkRoles() {
    using namespace limusic;
    const structure::Groove strong{.09,.8,.15,.07,.8,4}, quiet{.012,.08,.04,0.,.1,4};
    const structure::Vocal start{.5,1.,0.};
    Audio probe(5*rate);
    const auto role=[&](structure::Evidence e) {
        return std::string_view(structure::role(strong,strong,start,true,probe,.5,15.,e));
    };
    if (std::string_view(structure::role(strong,quiet,{},true,probe,.5,2.,{}))!="Intro" ||
        std::string_view(structure::role(strong,quiet,{},false,probe,.5,2.,{}))!="Outro" ||
        std::string_view(structure::role(strong,quiet,{},true,probe,.5,18.,{}))!="Drop" ||
        std::string_view(structure::role(quiet,strong,{},true,probe,.5,18.,{}))!="Breakdown") return false;
    if (role({1.,1.})!="Vocal entry") return false;
    for (int i=rate/2;i<5*rate/2;++i) {
        const double hz=(i/(rate/4))%2 ? 440. : 330.;
        const float v=float(.10*std::sin(2*std::numbers::pi*hz*i/rate));
        probe[i]={v,v};
    }
    if (role({})!="Vocal entry" || role({1.,1.})!="Hook" || role({.70,0.})!="Verse") return false;
    std::copy_n(probe.begin()+rate/2,2*rate,probe.begin()+5*rate/2);
    return role({})=="Hook";
}

inline bool checkStructure() {
    if (!checkRoles()) return false;
    using namespace limusic;
    constexpr int center=2*rate;
    Blend p;
    p.duration=4.;
    p.leftSpan=3.90;
    p.rightSpan=4.10;
    p.tempoRamp=true;
    p.beats=8;
    p.bpm=120.;
    Edge edge;
    edge.certainty=.95;
    Overlap o;
    o.outgoingOrigin=90.;
    o.stemMix=true;
    o.leadSwap=1.90;
    o.vocalIn=2.10;
    o.musicAt=4.;
    Audio a(4*rate),b=a,left=a,right=a,kit=a;
    Audio phrase(2*rate),clash=phrase;
    for (int i=0;i<4*rate;++i) {
        const double t=double(i)/rate;
        const float v=float(.12*std::sin(2*std::numbers::pi*440*t));
        const float d=i%(rate/2)<rate/8 ? .125f : .012f;
        kit[i]={d,-d};
        if (i<19*rate/10) left[i]={v,v};
        if (i>=21*rate/10) right[i]={v,v};
        a[i]={d+v+left[i].left,-d+v+left[i].right};
        b[i]={d+v+right[i].left,-d+v+right[i].right};
        if (i>=center) {
            const float w=float(.12*std::sin(2*std::numbers::pi*466.16*t));
            phrase[i-center]={v,v};
            clash[i-center]={w,w};
        }
    }
    structure::Faders f;
    f.capture(4*rate,[](double) {return layers::Envelope{{1,1,1,1},{1,1,1,1},1};});
    const auto run=[&] {
        structure::assess(o,p,edge,edge,a,b,left,right,kit,{},0,kit,2.,.5,7*rate,&f);
    };
    run();
    if (o.lyricSupport || o.phraseHarmony<.8 || o.entrySection!="Vocal entry" ||
        o.exitSection!="Vocal release" || o.phraseFit<.75) return false;
    const double plain=o.phraseFit;
    o.outgoingPhrases.push_back({89.,90.+tempo::fraction(p,o.leadSwap)*p.leftSpan,1.,1.});
    run();
    if (!o.lyricSupport || o.phraseFit<=plain || o.phraseFit>plain+.026) return false;
    o.outgoingPhrases.clear();
    o.incomingPhrases.push_back({7.+tempo::fraction(p,o.vocalIn)*p.rightSpan,12.,1.,1.});
    const Audio repeat(kit.begin()+center,kit.end());
    const auto loop=[&](const Audio &music) {
        structure::assess(o,p,edge,edge,a,b,left,right,repeat,music,center,kit,2.,.5,7*rate);
    };
    loop(phrase);
    if (!o.lyricSupport || o.phraseHarmony<.8) return false;
    loop(clash);
    if (o.phraseHarmony>.20) return false;
    o.winner=0;
    MixTrial trial{"stem_exchange",16.,0.,0.,0.,0.};
    trial.loopBeats=16;
    trial.cycleBeats=8;
    trial.kitCycleBeats=4;
    trial.kitOffsetBeats=4;
    trial.donorOptions=6;
    trial.donorGain=.08;
    o.trials={trial};
    QJsonObject result;
    reportMethod(result,{},o,p,0.);
    if (!result["lyricSupport"].toBool() || result["phraseHarmony"].toDouble(1.)>.20 ||
        result["kitCycleBeats"].toInt()!=4 || result["kitOffsetBeats"].toInt()!=4 ||
        result["cycleBeats"].toInt()!=8 || result["donorOptions"].toInt()!=6 ||
        result["donorGain"].toDouble()!=.08) return false;
    // The same hints over silence supply neither an identity nor a score.
    a=b=left=right=kit=Audio(4*rate);
    run();
    return !o.lyricSupport && o.phraseFit==.5 && o.phraseHarmony==.5 &&
           o.entrySection=="Unknown" && o.exitSection=="Unknown";
}
