// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_unlocked_exchange.h"

inline bool checkUnlockedExchange() {
    using namespace limusic;
    using namespace limusic::layers;
    Audio a(6*rate), b=a;
    Parts left{a,a,a}, right=left;
    for (int i=0;i<int(a.size());++i) {
        const double t=double(i)/rate;
        const auto tone=[&](int hz) {return float(std::sin(2.*std::numbers::pi*hz*t));};
        const float v=t<2.70 ? .12f*tone(440) : 0.f, w=t>=3.30 ? .12f*tone(440) : 0.f;
        const float x=t>=2.60 && t<2.64 ? .23f*tone(1375) : 0.f;
        const float y=t>=3. && t<3.04 ? .23f*tone(1025) : 0.f;
        const float low=.09f*tone(110);
        left.drums[i]={x,x};
        right.drums[i]={y,y};
        left.bass[i]=right.bass[i]={low,low};
        left.voice[i]={v,v};
        right.voice[i]={w,w};
        const float dryA=x+v+low+.15f*tone(880), dryB=y+w+low+.15f*tone(1760);
        a[i]={dryA,dryA};
        b[i]={dryB,dryB};
    }
    Overlap report;
    report.leadSwap=2.8;
    report.vocalIn=3.2;
    report.phraseFlags=3;
    auto mixed=a;
    auto run=[&](double risk) {
        return unlocked::render(mixed,b,left,right,3.,.5,report,
                                [risk](const Slice &, const Slice &){return risk;});
    };
    if (run(0.)) return false;
    report.deepMix=true;
    if (run(.45)) return false;
    report.leadSwap=2.45;
    if (run(0.)) return false;
    report.leadSwap=2.8;
    auto drum=right.drums;
    std::fill(right.drums.begin(),right.drums.end(),Stereo{});
    if (run(0.)) return false;
    right.drums.swap(drum);
    if (report.winner>=0 || !report.trials.empty()) return false;
    for (int i=0;i<int(a.size());++i)
        if (mixed[i].left!=a[i].left || mixed[i].right!=a[i].right) return false;
    if (!run(0.) || report.winner<0 || !report.stemMix || !report.outgoingVoiceMeasured) return false;
    const auto &trial=report.trials.at(report.winner);
    if (std::string(trial.method)!="stem_exchange" || trial.beats || trial.shared || trial.locked ||
        trial.lockedRun || trial.total<1. || trial.longest<.7 || std::abs(report.drumsAt-3.)>.04 ||
        std::abs(report.drumsAt-report.exchange)<.10 || std::abs(report.drumsAt-report.musicAt)<.95)
        return false;
    const unlocked::Gates gates{report.drumsAt,report.exchange,report.musicAt,report.stemAffinity};
    for (int i=0;i<int(a.size());++i) {
        const auto t=double(i)/rate;
        if (unlocked::faders(gates,2.8,3.2,t,true).rhythm * unlocked::faders(gates,2.8,3.2,t,false).rhythm>0.)
            return false;
        if (!(std::abs(mixed[i].left)<=1.f && std::abs(mixed[i].right)<=1.f)) return false;
        if (i<rate || i>=5*rate) {
            const auto &dry=i<rate ? a[i] : b[i];
            if (mixed[i].left!=dry.left || mixed[i].right!=dry.right) return false;
        }
    }
    return true;
}
