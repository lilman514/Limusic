/*
 * Copyright (C) 2026 SFG545
 *
 * This file is part of Orchard.
 *
 * Orchard is free software: you can redistribute it and/or modify it under the
 * terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option) any
 * later version.
 *
 * Orchard is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR
 * A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
 * details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with Orchard. If not, see <https://www.gnu.org/licenses/>.
 */
// Modified for Limusic, 2026-12-29.
#include "adaptive_mix_controller.h"
#include "mix_comparison.h"
#include "../dj_audition_score.h"
#include "../dj_prepared.h"
#include "adaptive_mix_diagram.h"
#include "../../lyrics/dj_wordplay.h"
#include <QDebug>
#include <QJsonArray>
#include <QJsonObject>
#include <QSettings>
#include <cmath>
#include <limits>
#include <utility>

namespace {
bool validStyle(const QString &choice) {
  return choice == "natural" || choice == "balanced" || choice == "dj";
}
}

AdaptiveMixController::AdaptiveMixController(QObject *parent)
    : QObject(parent) {
  QSettings settings;
  m_choice = settings.value("playback/previewMixStyle", "balanced").toString();
  if (!validStyle(m_choice))
    m_choice = "balanced";
  m_intensity = qBound(0, settings.value("playback/previewMixIntensity", 50).toInt(), 100);
  m_mode = settings.value("playback/crossfadeMode", "standard").toString();
  if (m_mode != "adaptive")
    m_mode = "standard";
  m_compareTimer.setSingleShot(true);
  connect(&m_compareTimer, &QTimer::timeout, this, &AdaptiveMixController::compareNext);
  connect(&m_worker, &AdaptiveMixWorker::finished, this, &AdaptiveMixController::receive);
  connect(&m_worker, &AdaptiveMixWorker::failed, this, [this](const QString &message) {
    if (m_comparing) decline(message);
    else if (m_preparing) fail(message);
  });
}
AdaptiveMixController::~AdaptiveMixController() = default;
void AdaptiveMixController::setDjMode(bool active) {
  active = active && m_available;
  if (m_djMode == active) return;
  m_djMode = active;
  emit modeChanged();
  emit optionsChanged();
}

void AdaptiveMixController::setMixStyleChoice(const QString &choice) {
  if (m_djMode || choice == m_choice || !validStyle(choice))
    return;
  m_choice = choice;
  QSettings().setValue("playback/previewMixStyle", choice);
  emit optionsChanged();
  emit replanRequested();
}

void AdaptiveMixController::setIntensity(int value) {
  value = qBound(0, value, 100);
  if (value == m_intensity)
    return;
  m_intensity = value;
  QSettings().setValue("playback/previewMixIntensity", value);
  emit optionsChanged();
  emit replanRequested();
}

void AdaptiveMixController::setPairChoice(const QString &value) {
  if (m_pair.isEmpty() || m_pairChoice == value ||
      (value != "auto" && value != "short" && value != "full"))
    return;
  m_pairChoice = value;
  if (value != "auto" && refining()) return lockPlan();
  emit changed();
}

void AdaptiveMixController::setMode(const QString &mode) {
  const QString normalized =
      mode == "adaptive" ? mode : QStringLiteral("standard");
  if (m_djMode || normalized == m_mode || (!m_available && normalized == "adaptive"))
    return;
  clear();
  m_mode = normalized;
  QSettings().setValue("playback/crossfadeMode", m_mode);
  emit modeChanged();
}
void AdaptiveMixController::setAvailable(bool available) {
  if (available && !AdaptiveMixWorker::installed()) available = false;
  if (m_available == available)
    return;
  clear();
  m_available = available;
  emit modeChanged();
}
void AdaptiveMixController::clear() {
  resetSearch();
  if (m_preparing)
    m_worker.cancel();
  m_preparing = false;
  m_failed = false;
  m_pair.clear();
  m_strategy.clear();
  m_technique.clear();
  m_mixMethod.clear();
  m_bpm = 0;
  m_djExit.clear();
  m_earlyBeatmatch = false;
  m_djEntry.clear();
  m_pcm.clear();
  m_status.clear();
  m_previewPair = m_preparedStem = false;
  m_bassSwap = 0;
  m_explanation.clear();
  m_waveform.clear();
  m_mixDiagram.clear();
  m_measuredOverlap = -1.;
  m_pairChoice = "auto";
  m_outgoingStart = m_incomingCue = m_duration = 0;
  emit changed();
}
QString AdaptiveMixController::mixStyle() const {
  if (!ready()) return {};
  if (m_mixMethod == QStringLiteral("vocal_reply")) {
    const int link = m_mixDiagram.value("lyricLink").toInt();
    return link == 2 ? tr("Question & answer") : link == 1 ? tr("Wordplay") : tr("Vocal reply");
  }
  if (m_mixMethod == QStringLiteral("vocal_bridge")) return tr("Vocal bridge");
  if (m_mixMethod == QStringLiteral("melody_swap")) return tr("Melody swap");
  if (m_mixMethod == QStringLiteral("live_remix"))
    return m_mixDiagram.value("hybrid").toBool() ? tr("Vocal mashup") : tr("Live remix");
  if (m_mixMethod == QStringLiteral("percussion_relay")) return tr("Percussion relay");
  if (m_mixMethod == QStringLiteral("drum_tease")) return tr("Drum tease");
  if (m_mixMethod == QStringLiteral("hook_tease")) return tr("Hook tease");
  if (m_mixMethod == QStringLiteral("beat_cut")) return tr("Beat cut");
  if (m_mixMethod == QStringLiteral("bass_trade")) return tr("Bass handoff");
  if (m_mixMethod == QStringLiteral("drum_bridge")) return tr("Drum bridge");
  if (m_mixMethod == QStringLiteral("stem_exchange")) {
    if (m_mixDiagram.contains("loopBeats")) return tr("Loop remix");
    if (m_mixDiagram.contains("interludeBeats")) return tr("Stem interlude");
    const auto part = m_mixDiagram.value("tradePart").toString();
    if (part == "drums") return tr("Drum trade");
    if (part == "music") return tr("Music trade");
    return tr("Stem exchange");
  }
  if (m_mixMethod == QStringLiteral("vocal_carry")) return tr("Vocal overlay");
  if (m_mixMethod == QStringLiteral("harmonic_blend")) return tr("Harmonic blend");
  if (m_mixMethod == QStringLiteral("eq_sweep")) return tr("EQ sweep");
  if (m_mixMethod.isEmpty() && m_technique == QStringLiteral("ai_stems"))
    return tr("AI stem mix");
  if (m_technique == QStringLiteral("layered_mix"))
    return m_strategy == QStringLiteral("bass swap") ? tr("Layered bass swap") : tr("Layered mix");
  if (m_technique == QStringLiteral("phrase_mix")) return tr("Auto Mix");
  if (m_strategy == QStringLiteral("beatmatched crossfade")) return tr("Beatmatched");
  if (m_strategy == QStringLiteral("bass swap")) return tr("Bass swap");
  if (m_strategy == QStringLiteral("filtered blend")) return tr("Filtered blend");
  if (m_strategy == QStringLiteral("short fade")) return tr("Short fade");
  if (m_strategy == QStringLiteral("energy blend")) return tr("Early blend");
  if (m_strategy == QStringLiteral("equal-power crossfade")) return tr("Crossfade");
  return {};
}
void AdaptiveMixController::fail(const QString &message) {
  if (m_comparing) return decline(message);
  resetSearch();
  m_preparing = false;
  m_failed = true;
  m_pcm.clear();
  m_status = m_preparedStem ? tr("Checking another stem mix…") : tr("Short crossfade · %1").arg(message);
  qInfo().noquote() << "Auto Mix: plan failed" << m_label << message;
  emit changed();
}

void AdaptiveMixController::failPair(const QString &pair, const QString &message) {
  if (pair != m_pair && enabled()) {
    clear();
    m_pair = pair;
    fail(message);
  }
}

void AdaptiveMixController::prepare(const QString &pair, const QUrl &outgoing,
                                    const QUrl &incoming, double duration, double position,
                                    const QVariantMap &currentTrack, const QVariantMap &nextTrack,
                                    int, bool albumSequential, bool avoidStemExchange,
                                    const djbeat::Prepared *prepared) {
  if (pair == m_pair || !enabled()) return;
  clear();
  m_preparing = m_previewPair = true;
  m_status = tr("Preparing transition…");
  m_pair = pair;
  m_label = currentTrack["title"].toString() + " -> " + nextTrack["title"].toString();
  m_outgoingId = currentTrack["id"].toString();
  m_incomingId = nextTrack["id"].toString();
  m_outgoingDuration = duration;
  m_incomingDuration = nextTrack["durationSeconds"].toDouble();
  QJsonObject request;
  request["outgoingUrl"] = outgoing.toString();
  request["incomingUrl"] = incoming.toString();
  request["position"] = position;
  request["outgoingDuration"] = duration;
  request["incomingDuration"] = m_incomingDuration;
  request["albumSequential"] = albumSequential;
  request["adaptiveEdges"] = !albumSequential;
  request["fadeSeconds"] = 6;
  request["style"] = mixStyleChoice();
  request["intensity"] = m_intensity;
  if (m_djMode && avoidStemExchange) request["avoidStemExchange"] = true;
  if (m_lineTimings && mixStyleChoice() == "dj")
    djwords::append(request, m_lineTimings(currentTrack["id"].toString()),
                    m_lineTimings(nextTrack["id"].toString()), duration);
  if (m_djMode && m_position && duration - position > 12.) {
    request["refinePass"] = 0;
    m_request = request;
  }
  if (prepared) {
    m_preparedStem = true;
    const auto &header = prepared->header;
    const int pass = header["refinePass"].toInt();
    const bool avoided = avoidStemExchange && (header["mixMethod"].toString() == "stem_exchange" ||
                                                header["baseMethod"].toString() == "stem_exchange");
    if (!m_djMode || albumSequential || avoided || prepared->intensity != m_intensity ||
        prepared->from != m_outgoingId || prepared->to != m_incomingId ||
        pair != djbeat::planKey(m_outgoingId, m_incomingId) ||
        !(std::abs(prepared->outgoingDuration - duration) <= .25 &&
          std::abs(prepared->incomingDuration - m_incomingDuration) <= .25) ||
        !(position >= 0. && position < header["outgoingStart"].toDouble()) ||
        pass <= 0 || pass > prepared->round || !djbeat::confirmedStem(header) ||
        readMixDiagram(header, header["duration"].toDouble(), m_incomingDuration).isEmpty())
      return fail(tr("The prepared mix no longer matches this pair."));
    m_auditions.round = m_attempt = prepared->round;
    m_selectedPass = pass;
    qInfo() << "AdaptiveMix: adopting prepared stems | selected" << pass << "| through round" << m_attempt;
    return receive(header, prepared->pcm);
  }
  emit changed();
  m_worker.start(request);
}

void AdaptiveMixController::receive(const QJsonObject &object, const QByteArray &pcm) {
  if (!m_preparing && !m_comparing)
    return;
  if (object.contains("error")) {
    fail(object.value("error").toString());
    return;
  }
  const double start = object.value("outgoingStart").toDouble(-1);
  const double cue = object.value("incomingCue").toDouble(-1);
  const double length = object.value("duration").toDouble(-1);
  const auto nextEnd = m_incomingDuration > 0. ? m_incomingDuration : std::numeric_limits<double>::infinity();
  if (!djbeat::validRender(object, pcm, m_outgoingDuration, nextEnd))
    return fail(tr("Invalid rendered overlap."));
  if (m_comparing && !prefer(object)) return;
  m_outgoingStart = start;
  m_incomingCue = cue;
  m_duration = length;
  if (m_previewPair) {
    m_measuredOverlap = -1.;
    m_waveform.clear();
    m_mixMethod = object.value("mixMethod").toString();
    const double together = object.value("overlapSeconds").toDouble(-1.);
    if (together >= 0 && together <= m_duration + .01) m_measuredOverlap = together;
    m_mixDiagram = readMixDiagram(object, m_duration, m_incomingDuration);
    const auto reason = object.value("reason").toString();
    if (m_mixMethod == "stem_exchange" && m_mixDiagram.contains("loopBeats"))
      m_explanation = tr("Current instrumental under the next vocal for %1 bars").arg(m_mixDiagram.value("loopBeats").toInt() / 4);
    else if (m_mixMethod == "stem_exchange" && m_mixDiagram.contains("interludeBeats"))
      m_explanation = tr("Next drums under the current lead for %1 bars").arg(m_mixDiagram.value("interludeBeats").toInt() / 4);
    else if (m_mixMethod == "melody_swap")
      m_explanation = object.value("remixOutgoing").toBool() ? tr("Carry the current melody over the next rhythm")
                                                           : tr("Bring the next melody over the current rhythm");
    else if (object.value("dropMatch").toBool()) m_explanation = tr("Match the next drop to the outgoing beat");
    else if (reason == "vocal") m_explanation = tr("Leave room for vocals");
    else if (reason == "outro") m_explanation = tr("Bring in the next track before the energy drops");
    else if (reason == "key") m_explanation = tr("Avoid a key clash");
    else if (reason == "energy") m_explanation = tr("Balance the change in energy");
    else if (reason == "tempo") m_explanation = tr("Tempos are far apart");
    else if (reason == "gentle") m_explanation = tr("Keep the ending intact");
    else if (reason == "quiet") m_explanation = tr("Blend quieter passages");
    else if (reason == "beat") m_explanation = tr("Align the beats");
    else if (reason == "phrase") m_explanation = tr("Line up the phrases");
    else m_explanation = tr("Uncertain beat");
    const auto overview = object.value("overview").toArray();
    if (overview.size() == 72)
      m_waveform = overview.toVariantList();
    m_bassSwap = qBound(0., object.value("bassSwap").toDouble(), m_duration);
    if (m_djMode) {
      m_djExit = object.value("djExit").toObject().toVariantMap();
      m_earlyBeatmatch = object.value("earlyBeatmatch").toBool();
      m_djEntry = object.value("djEntry").toObject().toVariantMap();
    }
  }
  m_strategy = object.value("strategy").toString();
  m_technique = object.value("technique").toString();
  m_bpm = object.value("targetBpm").toDouble();
  const bool stemMix = object.value("stemMix").toBool();
  const QString separator = object.value("separator").toString();
  const bool aiMix = !m_mixMethod.isEmpty() && mixcomparison::separatedParts(object);
  QString selection;
  if (!m_mixMethod.isEmpty()) {
    selection = QStringLiteral("| mixMethod %1 | mixRevision %2 | mixCandidates %3 | mixScore %4 | stemMix %5 | separator %6")
                    .arg(m_mixMethod).arg(object.value("mixRevision").toInt())
                    .arg(object.value("mixCandidates").toInt()).arg(object.value("mixScore").toDouble(), 0, 'g', 8)
                    .arg(stemMix ? QStringLiteral("true") : QStringLiteral("false"), separator);
    for (const auto *name : {"dropMatch", "tempoRamp", "remixOutgoing"}) {
      const auto flag = object.value(QLatin1String(name));
      if (flag.isBool()) selection += QStringLiteral(" | %1 %2").arg(QLatin1String(name),
          flag.toBool() ? QStringLiteral("true") : QStringLiteral("false"));
    }
    if (m_mixDiagram.value("hybrid").toBool()) selection += QStringLiteral(" | hybrid true");
    for (const auto *field : {"vocalShift", "interludeBeats", "loopBeats", "tradePart"}) {
      const auto key = QString::fromLatin1(field);
      if (m_mixDiagram.contains(key)) selection += QStringLiteral(" | %1 %2").arg(key, m_mixDiagram.value(key).toString());
    }
    if (object.contains("baseMethod"))
      selection += QStringLiteral(" | baseMethod %1 | lyricLink %2").arg(object["baseMethod"].toString())
                       .arg(object["lyricLink"].toInt());
    for (const auto *name : {"drumsAt", "exchange", "musicAt", "dropAt", "replyFrom", "replyTo", "replySource",
                             "remixFrom", "remixTo", "previewFrom", "previewTo", "tradeFrom", "tradeTo",
                             "vocalSource", "interludeFrom", "interludeTo"}) {
      const auto key = QString::fromLatin1(name);
      const double t = object.value(key).toDouble(m_mixDiagram.value(key, -1.).toDouble());
      if (t >= 0.) selection += QStringLiteral(" | %1 %2 s").arg(key).arg(t, 0, 'f', 2);
    }
    if (object.value("houseGroove").toBool()) {
      selection += QStringLiteral(" | four-on-the-floor | entry shift %1 bars | lock %2 beats")
                       .arg(object.value("houseShiftBars").toInt()).arg(object.value("beats").toInt());
    }
    if (object.contains("lockedRun")) {
      selection += QStringLiteral(" | mixBeats %1 | sharedBeats %2 | locked overlap %3 s | locked run %4 s")
                       .arg(object.value("mixBeats").toInt()).arg(object.value("sharedBeats").toInt())
                       .arg(object.value("lockedOverlap").toDouble(), 0, 'f', 1)
                       .arg(object.value("lockedRun").toDouble(), 0, 'f', 1);
    }
  }
  // A full-track candidate can win after separation. Log its analysis separately from audible gates.
  const bool fullTracks = !m_mixMethod.isEmpty() && !stemMix;
  QString separation;
  if (object.contains("stemMs")) {
    separation = QStringLiteral("| UMX-HQ %1 ms").arg(object.value("stemMs").toInt());
    if (fullTracks)
      separation += QStringLiteral(" (analysis only)");
    else
      separation += QStringLiteral(" | vocal in %1 s | gaps %2/%3")
                        .arg(object.value("vocalIn").toDouble(), 0, 'f', 2)
                        .arg(object.value("outgoingGap").toBool()).arg(object.value("incomingGap").toBool());
  }
  const int loopBeats = object.value("loopBeats").toInt();
  const double kickLock = object.value("kickLock").toDouble();
  const double drumSimilarity = object.value("drumSimilarity").toDouble(-1.);
  qInfo().noquote() << "AdaptiveMix: plan" << "Limusic" << m_label << "| strategy" << m_strategy
                    << "| technique" << m_technique << selection << separation
                    << (object.contains("stemFallback") ? QStringLiteral("| DSP %1")
                        .arg(object.value("stemFallback").toString()) : QString())
                    << (drumSimilarity >= 0. && drumSimilarity <= 1. ? QStringLiteral("| drum similarity %1")
                        .arg(drumSimilarity, 0, 'f', 3) : QString())
                    << (!fullTracks && object.contains("backingIn") ? QStringLiteral("| backing in %1 s")
                        .arg(object.value("backingIn").toDouble(), 0, 'f', 2) : QString())
                    << (!fullTracks && object.contains("leadSwap") ? QStringLiteral("| lead swap %1 s")
                        .arg(object.value("leadSwap").toDouble(), 0, 'f', 2) : QString())
                    << (object.contains("overlapSeconds") ? QStringLiteral("| overlap %1 s | sustained %2 s")
                        .arg(object.value("overlapSeconds").toDouble(), 0, 'f', 1)
                        .arg(object.value("longestOverlap").toDouble(), 0, 'f', 1) : QString())
                    << "| bpm" << m_bpm << "| out" << m_outgoingStart << "| cue"
                    << m_incomingCue << "| dur" << m_duration
                    << "| left" << m_outgoingDuration - m_outgoingStart << "| reason" << object.value("reason").toString()
                    << (object.contains("exchange") ? QStringLiteral("| handoff left %1").arg(
                        m_outgoingDuration - m_outgoingStart - object.value("exchange").toDouble(), 0, 'f', 2) : QString())
                    << (loopBeats > 0 ? QStringLiteral("| loop %1 beats").arg(loopBeats) : QString())
                    << (kickLock != 0 ? QStringLiteral("| kick lock %1 ms").arg(kickLock) : QString());
  m_pcm = pcm;
  if (!m_request.isEmpty()) accept(object);
  m_preparing = false;
  m_status = (aiMix ? tr("%1 · AI stems · %2") : tr("%1 · %2")).arg(mixStyle(), m_explanation);
  emit changed();
}
