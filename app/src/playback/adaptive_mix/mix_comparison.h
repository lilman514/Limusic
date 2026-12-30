// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <utility>

namespace mixcomparison {
inline bool separatedParts(const QJsonObject &p) {
  const auto model = p["separator"].toString();
  return p["stemMix"].toBool() && (model == "umxhq" || model == "stem-fission-small");
}

// The renderer sums overload energy across the entire window but reports
// it on an eight-beat scale. Compare equal exposure across different lengths.
inline double pressure(const QJsonObject &p) {
  const double beats = p["duration"].toDouble() * p["targetBpm"].toDouble() / 60.;
  return p["peakStress"].toDouble() * std::sqrt(8. / std::max(8., beats));
}

inline bool staged(const QJsonObject &p) {
  return separatedParts(p) &&
         p["drumsAt"].toDouble(-1.) >= 0. && p["musicAt"].toDouble(-1.) >= 0. &&
         p["stemAffinity"].toDouble() >= .55 &&
         std::abs(p["drumsAt"].toDouble() - p["musicAt"].toDouble()) >= .30;
}

inline constexpr double freezeSeconds = 8.;

inline bool timedExchange(const QJsonObject &p) {
  const auto method = p["mixMethod"].toString();
  return (method == "stem_exchange" || method == "live_remix" || method == "percussion_relay") &&
         staged(p) && p["targetBpm"].toDouble() > 0. && p["mixBeats"].toInt() >= 8 &&
         p["lockedRun"].toDouble() > 0. && !p["mixVeto"].toBool();
}

// A timing check repeats the winning audition, without consuming a new cue or loop length.
struct Auditions {
  int round = 0;
  bool pending = false;
  QJsonObject request;

  bool checking() const { return request.contains("stemTiming"); }

  void accepted(const QJsonObject &best) {
    pending = round > 0 && !checking() && timedExchange(best);
  }

  const QJsonObject &next(const QJsonObject &base, const QJsonObject &best, int pass, double position) {
    const double left = best["outgoingStart"].toDouble() - position;
    if (std::exchange(pending, false) && left > freezeSeconds + 4.) {
      request.insert("stemTiming", QJsonObject{{"drumsAt", best["drumsAt"]}, {"musicAt", best["musicAt"]}});
    } else {
      request = base;
      request.insert("auditionRound", ++round);
      request.insert("bestCuePass", best["cuePass"].toInt());
      if (best.contains("sectionRank")) {
        request.insert("sectionRank", best["sectionRank"]);
        request.insert("sectionShift", best["sectionShift"]);
      }
      request.insert("remaining", left - freezeSeconds);
      const double beats = best["targetBpm"].toDouble()/60.;
      const double spread = std::abs(best["musicAt"].toDouble()-best["drumsAt"].toDouble());
      request.insert("extendSection", beats > 0. &&
          (best["lockedRun"].toDouble()*beats < 12. || (spread>0. && spread*beats<8.)));
      if (beats>0. && left>22. && round%3==0 && !base["avoidStemExchange"].toBool())
        request.insert("loopBars", 4 << (((round-1)/3)%3));
    }
    request.insert("position", position);
    request.insert("refinePass", pass);
    return request;
  }
};

inline bool compactOverlay(const QJsonObject &p) {
  const QString method = p["mixMethod"].toString();
  return (method == "drum_bridge" || method == "vocal_carry" || method == "vocal_bridge") &&
         (p["mixBeats"].toDouble() < 4. || p["sharedBeats"].toDouble() < 3.);
}

// A long file or a lingering vocal tail alone is not a long remix. Compare
// the sustained, simultaneously audible beats around each actual handoff.
inline double merit(const QJsonObject &p) {
  const double bpm = p["targetBpm"].toDouble();
  const auto bars = [bpm](double seconds) { return std::clamp(seconds * bpm / 240., 0., 6.); };
  const double run = bars(p["lockedRun"].toDouble());
  const double heard = bars(p["lockedOverlap"].toDouble());
  const bool separated = separatedParts(p);
  const double affinity = p["stemAffinity"].toDouble();
  const double gap = std::abs(p["drumsAt"].toDouble() - p["musicAt"].toDouble());
  const double spread = bpm > 0. ? bars(gap) : gap / 2.;
  const double phrase = p["remixTo"].toDouble() - p["remixFrom"].toDouble();
  const double continuous = p["longestOverlap"].toDouble();
  const double heardRun = bpm > 0. ? run : continuous / 2.;
  const double arrangement = staged(p) ? std::min({heardRun, 1.5, spread * affinity + .6 * bars(phrase)}) : 0.;
  const double overlay = compactOverlay(p) ? .24 + .16 * std::max(0.,1.-heardRun) : 0.;
  // An unclocked handoff can have real overlap without a shared beat.
  const double freeTime = bpm > 0. ? 0. : .12 * std::min(continuous, 3.) +
      .05 * std::min(p["overlapSeconds"].toDouble(), 5.);
  const double structure = separated ? .32 * (p["phraseFit"].toDouble(.5) - .5)
                                    + .22 * (p["phraseHarmony"].toDouble(.5) - .5) : 0.;
  return .36 * std::sqrt(run) + .18 * std::sqrt(heard) + structure
      + .20 * std::min(1., p["sharedBeats"].toDouble()/12.) + .66 * arrangement + freeTime - overlay
      + .60 * p["energyFit"].toDouble(.5) + .24 * p["drumSimilarity"].toDouble(.5)
      + .10 * p["dropMatch"].toBool() + .16 * p["earlyBeatmatch"].toBool()
      + .12 * separated + .11 * p["outgoingGap"].toBool() + .09 * p["incomingGap"].toBool()
      - .9 * p["levelError"].toDouble() - .75 * p["bassError"].toDouble()
      - 2. * pressure(p) - .08 * std::clamp(p["mixScore"].toDouble(), -3., 3.);
}

inline bool sameExchange(const QJsonObject &a, const QJsonObject &b) {
  if (!timedExchange(a) || !timedExchange(b) || !a["incomingCue"].isDouble() || !a["cuePass"].isDouble())
    return false;
  for (const auto *field : {"mixMethod", "mixBeats", "beats", "cuePass", "targetBpm", "duration", "outgoingStart",
                             "incomingCue", "exchange", "dropAt", "tempoRamp", "loopBeats", "cycleBeats",
                             "kitCycleBeats", "kitOffsetBeats", "musicOffsetBeats", "sectionRank", "sectionShift",
                             "interludeBeats", "interludeFrom", "interludeTo", "tradePart", "tradeFrom", "tradeTo",
                             "hybrid", "vocalShift", "vocalSource", "remixOutgoing", "remixFrom", "remixTo",
                             "previewFrom", "previewTo", "leadSwap", "vocalIn"})
    if (a.value(field) != b.value(field)) return false;
  return true;
}

inline bool improvedTiming(const QJsonObject &a, const QJsonObject &b) {
  const auto gain = b["timingGain"].toDouble();
  if (!(gain > 0. && gain <= 1.) || b["timingChecks"].toInt() <= 0 || !sameExchange(a, b)) return false;
  // Gate timing can move a boundary by one 100 ms measurement bin. Keep the continuous beat run intact.
  if (b["lockedRun"].toDouble() + .001 < a["lockedRun"].toDouble() ||
      b["sharedBeats"].toDouble() < a["sharedBeats"].toDouble() ||
      b["lockedOverlap"].toDouble() + .101 < a["lockedOverlap"].toDouble() ||
      b["longestOverlap"].toDouble() + .101 < a["longestOverlap"].toDouble() ||
      b["overlapSeconds"].toDouble() + .101 < a["overlapSeconds"].toDouble() ||
      b["energyFit"].toDouble(.5) + .01 < a["energyFit"].toDouble(.5) ||
      b["drumSimilarity"].toDouble(.5) + .01 < a["drumSimilarity"].toDouble(.5) ||
      b["stemAffinity"].toDouble() + .02 < a["stemAffinity"].toDouble() ||
      b["levelError"].toDouble() > a["levelError"].toDouble() + .015 ||
      b["bassError"].toDouble() > a["bassError"].toDouble() + .015 ||
      pressure(b) > pressure(a) + .005) return false;
  return merit(b) + .015 * gain >= merit(a);
}

inline QString rejection(const QJsonObject &a, const QJsonObject &b, double position, bool timing = false) {
  if (position < 0. || !std::isfinite(position) ||
      std::min(a["outgoingStart"].toDouble(), b["outgoingStart"].toDouble()) <= position + freezeSeconds)
    return QStringLiteral("too close or paused");
  if (b["mixMethod"].toString() == "stem_exchange") {
    const double bpm = b["targetBpm"].toDouble();
    // A separated phrase alone cannot establish a shared clock for an Early Blend.
    if (bpm <= 0. && a["strategy"].toString() == "energy blend" && !a["stemMix"].toBool())
      return QStringLiteral("keep unclocked blend");
    if (b["loopBeats"].toInt() > 0 &&
        (bpm <= 0. || b["sharedBeats"].toInt() < 8 || (b["lockedRun"].toDouble()+.1)*bpm < 480. ||
         b["levelError"].toDouble() > a["levelError"].toDouble(.1) + .025 ||
         b["bassError"].toDouble() > a["bassError"].toDouble(.07) + .025 ||
         pressure(b) > pressure(a) + .01))
      return QStringLiteral("loop continuity or dynamics");
  }
  if (b["mixMethod"].toString() == "drum_bridge") {
    const double bpm = b["targetBpm"].toDouble();
    if (!b["bridgeVerified"].toBool() || bpm <= 0. || b["sharedBeats"].toInt() < 8 ||
        b["lockedRun"].toDouble() * bpm < 480.)
      return QStringLiteral("unverified drum bridge");
    if (a["mixMethod"].toString() != "drum_bridge" &&
        (staged(a) || b["lockedRun"].toDouble() < a["lockedRun"].toDouble() + 120. / bpm ||
         b["energyFit"].toDouble(.5) + .04 < a["energyFit"].toDouble(.5) ||
         b["bassError"].toDouble() > a["bassError"].toDouble(.07) + .025))
      return QStringLiteral("keep stronger handoff");
  }
  if (b["mixVeto"].toBool() || (a["earlyBeatmatch"].toBool() && !b["earlyBeatmatch"].toBool()) ||
      (a["targetBpm"].toDouble() > 0 && b["targetBpm"].toDouble() <= 0))
    return QStringLiteral("beat or mix veto");
  if ((a["outgoingGap"].toBool() && !b["outgoingGap"].toBool()) ||
      (a["incomingGap"].toBool() && !b["incomingGap"].toBool()) ||
      (a["outgoingVoiceMeasured"].toBool(true) && a["outgoingLeadEnd"].isDouble() &&
       b["outgoingLeadEnd"].toDouble(-1.) + .12 < a["outgoingLeadEnd"].toDouble()))
    return QStringLiteral("protect vocal phrase");
  if (b["energyFit"].toDouble(.5) + .14 < a["energyFit"].toDouble(.5) ||
      b["drumSimilarity"].toDouble(.5) + .18 < a["drumSimilarity"].toDouble(.5) ||
      b["peakStress"].toDouble() > .045 || pressure(b) > pressure(a) + .025 ||
      b["levelError"].toDouble() > a["levelError"].toDouble(.1) + .085 ||
      b["bassError"].toDouble() > a["bassError"].toDouble(.07) + .10)
    return QStringLiteral("energy or dynamics");
  if (b.contains("sectionShift") &&
      (!separatedParts(b) ||
       b["phraseFit"].toDouble() < .48 || b["phraseHarmony"].toDouble() < .40 ||
       b["phraseHarmony"].toDouble() + .14 < a["phraseHarmony"].toDouble(.5)))
    return QStringLiteral("weak phrase or harmonic match");
  if (staged(a) && compactOverlay(b)) return QStringLiteral("keep staggered handoff");
  if (compactOverlay(b) && b["longestOverlap"].toDouble() + .35 < a["longestOverlap"].toDouble() &&
      !b["outgoingGap"].toBool()) return QStringLiteral("shorter overlay");
  if (timing) {
    if (!improvedTiming(a, b)) return QStringLiteral("no safe timing gain");
  } else if (merit(b) < merit(a) + .065) return QStringLiteral("no clear improvement");
  return {};
}
} // namespace mixcomparison
