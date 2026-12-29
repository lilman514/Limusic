// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_entry.h"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace limusic {
inline std::vector<std::array<double,4>> phraseHints(const QJsonArray &rows,double end) {
    std::vector<std::array<double,4>> hints;
    for (const auto &value:rows) {
        const auto row=value.toArray();
        if (row.size()!=4) continue;
        const double first=row.at(0).toDouble(-1.), last=row.at(1).toDouble(-1.);
        const double repeat=row.at(2).toDouble(-1.), confidence=row.at(3).toDouble(-1.);
        if (first>=0. && first<last && last<=end && repeat>=0. && repeat<=1. &&
            confidence>=0. && confidence<=1.) hints.push_back({first,last,repeat,confidence});
        if (hints.size()==64) break;
    }
    return hints;
}

inline Overlap prepareOverlap(const QJsonObject &req, int pass, bool dj, const Blend &p,
                              const Edge &x, const Edge &y, const Audio &b, double total,
                              double offset, const QElapsedTimer &elapsed) {
    Overlap overlap;
    overlap.deepMix = pass > 0;
    overlap.avoidStemExchange = dj && req["avoidStemExchange"].toBool();
    overlap.refinementRound = std::max(0,pass);
    if (pass>0 && p.beats>=8 && p.bpm>0.) {
        const auto gates=req["stemTiming"].toObject();
        overlap.retime={gates["drumsAt"].toDouble(-1.),gates["musicAt"].toDouble(-1.)};
    }
    overlap.measureTiming = req["measureTiming"].toBool();
    overlap.latestExchange = total - offset - p.start - 3.01;
    const double headroom = (p.start + offset - req["position"].toDouble()) * 1000.;
    const double budget = std::min(82000., headroom - 3500.) - elapsed.elapsed();
    // On a busy CPU, spend the extra time only when the next handoff
    // is safely ahead. Leave time for scoring, transfer and player priming.
    overlap.budgetMs = pass == 0 ? 0 : int(std::clamp(budget, 0., 55000.));
    if (dj && p.beats >= 8 && p.bpm > 0) {
        const int bars=req["loopBars"].toInt();
        if (pass>0 && p.swap && !overlap.avoidStemExchange && (bars==4 || bars==8 || bars==16)) overlap.loopBars=bars;
        overlap.outgoingOrigin = offset+p.start;
        if (pass>0) {
            overlap.outgoingPhrases=phraseHints(req["outgoingPhrases"].toArray(),total);
            overlap.incomingPhrases=phraseHints(req["incomingPhrases"].toArray(),3600.);
        }
        for (const auto &hint : req["wordplay"].toArray()) {
            const auto link = hint.toArray();
            const double x = link.at(0).toDouble(-1.), y = link.at(1).toDouble(-1.);
            const int kind = link.at(2).toInt();
            if (link.size()==3 && x>=0 && x<=total && y>=0 && y<=84 && (kind==1 || kind==2))
                overlap.wordplay.push_back({x,y,double(kind)});
            if (overlap.wordplay.size() == 6) break;
        }
        const double room = double(b.size())/rate - p.cue - p.duration - 3.25;
        const int capacity = std::clamp(int(48./(p.duration+3.))-2, 0, 3);
        if (!overlap.loopBars && !p.dropAt && !p.shiftedBars && overlap.budgetMs >= 4000 && capacity && room > 0)
            overlap.entryOffsets = entry::offsets(x, y, p, room, capacity);
        QJsonArray options;
        for (int shift : overlap.entryOffsets)
            options.append(QJsonArray{shift, QJsonArray{}});
        QJsonArray times{QJsonArray{}, QJsonArray{}, int(std::floor(p.duration*50)), options};
        overlap.lineTimings = QJsonDocument(times).toJson(QJsonDocument::Compact).toStdString();
    }
    return overlap;
}
} // namespace limusic
