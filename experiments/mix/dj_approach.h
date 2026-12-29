// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_drop.h"
#include "dj_stems.h"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>

namespace limusic::drop {
inline double vocalRelease(const Blend &p, double t) {
    if (t >= p.duration) return p.start+p.leftSpan+t-p.duration;
    return p.start+tempo::fraction(p,t)*p.leftSpan;
}

inline bool stronger(const Blend &full, const Overlap &first, const Blend &shorter, const Overlap &other) {
    if (other.winner<0 || first.winner<0 || other.vocalIn<0 || !other.stemMix ||
        (first.phraseFlags & ~other.phraseFlags)) return false;
    if (first.leadSwap>=0 && vocalRelease(shorter,other.leadSwap)+.06<vocalRelease(full,first.leadSwap))
        return false;
    const auto &a=first.trials.at(first.winner), &b=other.trials.at(other.winner);
    const double beat=60./full.bpm;
    return !b.veto && b.score<a.score && b.lockedRun>=a.lockedRun+.5*beat &&
           b.locked>=a.locked-.25*beat && b.level<=a.level+.06 && b.bass<=a.bass+.08 &&
           b.stress<=a.stress+.018;
}

// Adding bars changes the context heard by the separator. If the longer
// approach produced little overlap, audition the original clock as well.
inline Audio renderApproach(const Audio &a, const Audio &b, const Edge &x, const Edge &y,
                            Blend &p, Overlap &first) {
    auto &memo=layers::StemMemo::current();
    const auto shorterWindow=[&] {
        return inTime(p,pulsePeriod(x),pulsePeriod(y),p.start+p.leftSpan);
    };
    const auto timing=[](double seconds) {
        QJsonArray times{QJsonArray{},QJsonArray{},int(std::floor(seconds*50)),QJsonArray{}};
        return QJsonDocument(times).toJson(QJsonDocument::Compact).toStdString();
    };
    // A gate audition uses only the winning window. The separator checks
    // the exact fitted samples and options before reusing its last result.
    if (first.retime.drums>=0.) {
        if (p.prependedBeats && memo.shorter) {
            const auto shorter=shorterWindow();
            first.outgoingOrigin+=shorter.start-p.start;
            first.latestExchange+=p.start-shorter.start;
            first.entryOffsets.clear();
            first.lineTimings=timing(shorter.duration);
            p=shorter;
        }
        return render(a,b,x,y,p,&first);
    }
    memo.shorter=false;
    QElapsedTimer timer;
    timer.start();
    auto result=render(a,b,x,y,p,&first);
    if (first.loopBars || !p.prependedBeats || first.winner<0 || first.vocalIn<0 ||
        first.trials.at(first.winner).lockedRun*p.bpm>=480.) return result;
    const int budget=first.budgetMs-int(timer.elapsed())-1500;
    if (budget<std::max(4000,first.stemMs+1500)) return result;

    const auto shorter=shorterWindow();
    Overlap other;
    other.budgetMs=budget;
    other.deepMix=first.deepMix;
    other.avoidStemExchange=first.avoidStemExchange;
    other.refinementRound=first.refinementRound;
    other.fineTune=first.fineTune;
    other.measureTiming=first.measureTiming;
    other.wordplay=first.wordplay;
    other.outgoingPhrases=first.outgoingPhrases;
    other.incomingPhrases=first.incomingPhrases;
    other.outgoingOrigin=first.outgoingOrigin+shorter.start-p.start;
    other.latestExchange=first.latestExchange+p.start-shorter.start;
    other.lineTimings=timing(shorter.duration);
    const auto fullMemo=memo;
    try {
        auto alternate=render(a,b,x,y,shorter,&other);
        first.stemMs+=other.stemMs;
        if (stronger(p,first,shorter,other)) {
            other.stemMs=first.stemMs;
            first=std::move(other);
            p=shorter;
            memo.shorter=true;
            return alternate;
        }
    } catch (const std::runtime_error &) {
        // The first render is already complete.
    }
    memo=fullMemo;
    return result;
}
} // namespace limusic::drop
