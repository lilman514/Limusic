// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "engine.h"
#include "dj_tempo.h"
#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace limusic {
// Optional local lyrics can corroborate a measured gap. They must never
// override measured boundaries or expose the text to the worker.
inline bool corroborates(const QJsonArray &rows, double time, bool end) {
    for (const auto &row : rows) {
        const auto times = row.toArray();
        if (times.size()!=2 || !times[0].isDouble() || !times[1].isDouble()) continue;
        const double start = times[0].toDouble(), stop = times[1].toDouble();
        if (start < 0 || stop < start || stop-start > 30 || (end && stop == start)) continue;
        if (std::abs(time-(end ? stop : start)) <= .20) return true;
    }
    return false;
}

inline QJsonObject deckDiagram(const Overlap &o, const QString &method, double beats) {
    const auto &d = o.diagram;
    const double peak = std::max({1.e-9, *std::max_element(d.outgoing.begin(), d.outgoing.end()),
                                         *std::max_element(d.incoming.begin(), d.incoming.end())});
    const auto height = [peak](double power) {
        return int(std::round(100.*std::pow(power/peak,.34)));
    };
    QJsonArray outgoing, incoming, shared;
    for (int i=0; i<DeckDiagram::count; ++i) {
        outgoing.append(height(d.outgoing[i]));
        incoming.append(height(d.incoming[i]));
        shared.append(int(std::round(100.*std::clamp(d.shared[i],0.,1.))));
    }
    return {{"method",method}, {"beats",beats},
            {"outgoing",outgoing}, {"incoming",incoming}, {"shared",shared},
            {"exchange",o.exchange}, {"overlap",o.total}, {"longest",o.longest},
            {"leadSwap",o.stemMix && o.vocalIn>=0. ? o.leadSwap : -1.},
            {"vocalIn",o.stemMix ? o.vocalIn : -1.}};
}

inline void reportMethod(QJsonObject &reply, const QJsonObject &req, const Overlap &o,
                         const Blend &p, double offset) {
    reply["entrySection"]=QString::fromStdString(o.entrySection);
    reply["exitSection"]=QString::fromStdString(o.exitSection);
    reply["phraseFit"]=o.phraseFit;
    reply["phraseHarmony"]=o.phraseHarmony;
    reply["lyricSupport"]=o.lyricSupport;
    if (o.winner < 0) {
        const auto style = QString::fromLatin1(p.style).replace(' ', '_').replace('-', '_');
        auto diagram = deckDiagram(o,style,0.);
        const double peak = std::max({1., *std::max_element(o.outGain.begin(),o.outGain.end()),
                                          *std::max_element(o.inGain.begin(),o.inGain.end())});
        const auto curve = [peak](const auto &values) {
            QJsonArray points;
            for (double v:values) points.append(int(std::round(100.*v/peak)));
            return points;
        };
        diagram["outGain"] = curve(o.outGain);
        diagram["inGain"] = curve(o.inGain);
        reply["mixDiagram"] = diagram;
        return;
    }
    const auto &pick = o.trials.at(o.winner);
    if (o.retime.drums>=0.) {
        reply["timingChecks"] = o.timingChecks;
        reply["timingGain"] = pick.timingGain;
    }
    if (pick.musicFadeStart>=0.) reply["musicFadeStart"]=pick.musicFadeStart;
    reply["mixMethod"] = QString::fromLatin1(pick.method);
    if (std::string_view(pick.method)=="drum_bridge")
        reply["bridgeVerified"]=!pick.veto && pick.beats>=8 && pick.shared>=8;
    reply["mixRevision"] = 9;
    auto diagram = deckDiagram(o,QString::fromLatin1(pick.method),pick.beats);
    if (o.stemRoll.size()==4) {
        QJsonObject roll;
        const auto samples=[](const StemLane::Bins &values) {
            QJsonArray a;
            for (int v:values) a.append(v);
            return a;
        };
        int n=0;
        for (const auto *key:{"drums","bass","music","voice"}) {
            const auto &lane=o.stemRoll[n++];
            if (!lane.available) continue;
            roll[QLatin1String(key)]=QJsonObject{{"outLevel",samples(lane.outLevel)},{"inLevel",samples(lane.inLevel)},
                                                 {"outGain",samples(lane.outGain)},{"inGain",samples(lane.inGain)}};
        }
        diagram["stemRoll"]=roll;
    }
    reply["dropMatch"] = p.dropAt > 0.;
    reply["tempoRamp"] = p.tempoRamp;
    if (p.dropAt > 0.) {
        diagram["dropAt"] = reply["dropAt"] = p.dropAt;
        diagram["tempoRamp"] = p.tempoRamp;
        reply["dropFloor"] = p.dropFloor;
    }
    if (o.drumsAt >= 0.) {
        diagram["drumsAt"] = reply["drumsAt"] = o.drumsAt;
        diagram["musicAt"] = reply["musicAt"] = o.musicAt;
        reply["stemAffinity"] = o.stemAffinity;
    }
    if (pick.interludeBeats) {
        diagram["interludeFrom"] = reply["interludeFrom"] = pick.interludeFrom;
        diagram["interludeTo"] = reply["interludeTo"] = pick.interludeTo;
        diagram["interludeBeats"] = reply["interludeBeats"] = pick.interludeBeats;
    }
    if (pick.loopBeats) {
        diagram["loopBeats"]=reply["loopBeats"]=pick.loopBeats;
        diagram["cycleBeats"]=reply["cycleBeats"]=pick.cycleBeats;
        diagram["kitCycleBeats"]=reply["kitCycleBeats"]=pick.kitCycleBeats;
        diagram["kitOffsetBeats"]=reply["kitOffsetBeats"]=pick.kitOffsetBeats;
        diagram["musicOffsetBeats"]=reply["musicOffsetBeats"]=pick.musicOffsetBeats;
        reply["donorOptions"]=pick.donorOptions;
        reply["donorGain"]=pick.donorGain;
        if (pick.vocalShift) diagram["vocalShift"]=reply["vocalShift"]=pick.vocalShift;
    }
    if (pick.tradePart) {
        diagram["tradePart"] = reply["tradePart"] = QString::fromLatin1(pick.tradePart);
        diagram["tradeFrom"] = reply["tradeFrom"] = pick.tradeFrom;
        diagram["tradeTo"] = reply["tradeTo"] = pick.tradeTo;
    }
    if (pick.hybrid) {
        diagram["hybrid"] = reply["hybrid"] = true;
        diagram["vocalShift"] = reply["vocalShift"] = pick.vocalShift;
        diagram["vocalSource"] = reply["vocalSource"] = o.vocalSource;
    }
    if (o.remixFrom >= 0.) {
        diagram["remixOutgoing"] = reply["remixOutgoing"] = o.remixOutgoing;
        diagram["remixFrom"] = reply["remixFrom"] = o.remixFrom;
        diagram["remixTo"] = reply["remixTo"] = o.remixTo;
    }
    if (o.previewFrom >= 0.) {
        diagram["previewFrom"] = reply["previewFrom"] = o.previewFrom;
        diagram["previewTo"] = reply["previewTo"] = o.previewTo;
    }
    if (o.baseMethod) {
        diagram["baseMethod"] = reply["baseMethod"] = QString::fromLatin1(o.baseMethod);
        diagram["replyFrom"] = reply["replyFrom"] = o.replyFrom;
        diagram["replyTo"] = reply["replyTo"] = o.replyTo;
        diagram["replySource"] = reply["replySource"] = o.replySource;
        diagram["lyricLink"] = reply["lyricLink"] = o.lyricLink;
    }
    reply["mixDiagram"] = diagram;
    reply["houseGroove"] = p.houseGroove;
    reply["houseShiftBars"] = p.houseShiftBars;
    reply["sharedBeats"] = pick.shared;
    reply["lockedOverlap"] = pick.locked;
    reply["lockedRun"] = pick.lockedRun;
    reply["mixBeats"] = pick.beats;
    reply["mixCandidates"] = int(o.trials.size());
    reply["mixScore"] = pick.score;
    if (req.contains("refinePass")) {
        reply["levelError"] = pick.level;
        reply["bassError"] = pick.bass;
        reply["peakStress"] = pick.stress;
        reply["mixVeto"] = pick.veto != nullptr;
    }
    reply["stemMix"] = o.stemMix;
    if (!o.stemMix) reply["technique"] = reply.value("mixMethod");
    if (o.stemMix && o.vocalIn >= 0.) {
        const double prefix = p.layerIntro && p.beats>0 && p.bpm>0 ? p.duration - p.beats*60./p.bpm : 0.;
        const auto source = [&](double t, double span, double lock) {
            if (t <= lock) return t;
            if (t >= p.duration) return span+t-p.duration;
            if (p.tempoRamp) return tempo::fraction(p,t)*span;
            return lock+(t-lock)*(span-lock)/(p.duration-lock);
        };
        const double leave = p.start + offset + source(o.leadSwap,p.leftSpan,prefix);
        const double enter = p.cue + p.duration - p.rightSpan + source(o.vocalIn,p.rightSpan,0.);
        reply["outgoingLeadEnd"] = leave;
        reply["incomingLeadStart"] = enter;
        reply["exitLineConfirmed"] = (o.phraseFlags & 1) &&
            corroborates(req["outgoingLines"].toArray(),leave,true);
        reply["entryLineConfirmed"] = (o.phraseFlags & 2) &&
            corroborates(req["incomingLines"].toArray(),enter,false);
    }
    if (!req["measureTiming"].toBool()) return;
    reply["leadRise20ms"] = o.leadRise;
    reply["leadLevelAtCue"] = o.leadLevel;
    if (o.exitFade>0) {
        reply["leadFall20ms"] = o.leadFall;
        reply["exitLevelAtCue"] = o.exitLevel;
        reply["exitFadeSeconds"] = o.exitFade;
    }
    reply["cueChangeDb"] = o.cueChange;
    reply["entryGap"] = bool(o.phraseFlags & 2);
    reply["replyCheck"] = QString::fromLatin1(o.replyEvidence.status);
    reply["replySecondsAfterGate"] = o.replyEvidence.afterGate;
    reply["replyGaps"] = o.replyEvidence.gaps;
    QJsonArray trials;
    for (const auto &t : o.trials)
        trials.append(QJsonObject{{"method",QString::fromLatin1(t.method)}, {"beats",t.beats}, {"melodyOutgoing",t.melodyOutgoing},
            {"drumsAt",t.drumsAt}, {"musicAt",t.musicAt}, {"hybrid",t.hybrid}, {"vocalShift",t.vocalShift},
            {"tradePart",QString::fromLatin1(t.tradePart ? t.tradePart : "")}, {"interludeBeats",t.interludeBeats},
            {"loopBeats",t.loopBeats}, {"cycleBeats",t.cycleBeats}, {"kitCycleBeats",t.kitCycleBeats},
            {"kitOffsetBeats",t.kitOffsetBeats}, {"musicOffsetBeats",t.musicOffsetBeats},
            {"donorOptions",t.donorOptions}, {"donorGain",t.donorGain},
            {"score",t.score}, {"overlapSeconds",t.total}, {"longestOverlap",t.longest},
            {"sharedBeats",t.shared}, {"lockedOverlap",t.locked}, {"lockedRun",t.lockedRun},
            {"veto",QString::fromLatin1(t.veto ? t.veto : "")}, {"level",t.level}, {"bass",t.bass}, {"stress",t.stress}});
    reply["mixTrials"] = trials;
}
} // namespace limusic
