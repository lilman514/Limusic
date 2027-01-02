// SPDX-License-Identifier: AGPL-3.0-or-later
#include "adaptive_mix_controller.h"
#include "adaptive_mix_diagram.h"
#include "mix_comparison.h"
#include "../dj_audition_score.h"
#include "../../lyrics/dj_wordplay.h"
#include <QDebug>

using mixcomparison::freezeSeconds;

QString AdaptiveMixController::comparisonStage() const {
  if (!refining() || !m_comparing) return {};
  if (m_auditions.checking()) return QStringLiteral("timing");
  if (m_auditions.request.contains("loopBars")) return QStringLiteral("loops");
  if (m_auditions.round >= 4 && m_auditions.round % 3 == 1 &&
      m_auditions.request["remaining"].toDouble() >= 6.) return QStringLiteral("phrases");
  return QStringLiteral("stems");
}

void AdaptiveMixController::resetSearch() {
  m_compareTimer.stop();
  if (m_comparing) m_worker.cancel();
  m_request = {};
  m_best = {};
  m_auditions = {};
  m_comparing = m_locked = false;
  emit comparisonStageChanged();
  m_selectedPass = m_attempt = 0;
}

void AdaptiveMixController::lockPlan() {
  if (!refining()) return;
  m_compareTimer.stop();
  if (m_comparing) m_worker.cancel();
  m_comparing = false;
  m_locked = true;
  emit comparisonStageChanged();
  m_request = {};
  m_best = {};
  m_auditions = {};
  qInfo() << "AdaptiveMix: locked pass" << m_selectedPass << "at" << m_outgoingStart;
  emit changed();
}

void AdaptiveMixController::guardCue(double position) {
  if (refining() && position + freezeSeconds >= m_outgoingStart) lockPlan();
}

void AdaptiveMixController::scheduleComparison() {
  m_comparing = false;
  emit comparisonStageChanged();
  const double current = m_position();
  const double left = m_outgoingStart - std::max(0., current);
  if (m_request.isEmpty() || m_pairChoice != "auto" || left <= freezeSeconds) {
    m_request = {};
    m_best = {};
    m_auditions = {};
    return;
  }
  // One job at a time. Keep the current PCM playable between jobs and
  // never let a scheduled comparison delay the start of the handoff.
  const double delay = !m_auditions.round || m_auditions.pending ? .12 : m_auditions.round == 1 ? 1.5 :
      std::clamp((left - freezeSeconds)*.055, 1.2, 7.);
  m_compareTimer.start(qRound(std::min(delay,left-freezeSeconds)*1000.)+1);
}

void AdaptiveMixController::compareNext() {
  if (!refining() || m_comparing) return;
  const double current = m_position();
  if (current < 0. || !std::isfinite(current)) {
    m_compareTimer.start(1000);
    return;
  }
  if (m_outgoingStart - current <= freezeSeconds) return lockPlan();
  if (m_lineTimings && !m_auditions.pending)
    djwords::refresh(m_request, m_lineTimings, m_outgoingId, m_incomingId, m_outgoingDuration);
  const auto &request = m_auditions.next(m_request, m_best, ++m_attempt, current);
  m_comparing = true;
  qInfo() << "AdaptiveMix: comparing pass" << m_attempt << "| available" << m_outgoingStart - current
          << "| round" << m_auditions.round << "| timing" << m_auditions.checking();
  m_worker.start(request);
  emit comparisonStageChanged();
}

void AdaptiveMixController::decline(const QString &reason) {
  qInfo().noquote() << "AdaptiveMix: kept pass" << m_selectedPass << "| tried" << m_attempt << "|" << reason;
  scheduleComparison();
  emit changed();
}

bool AdaptiveMixController::prefer(const QJsonObject &candidate) {
  QString reason;
  if (candidate.value("refinePass").toInt(-1) != m_attempt ||
      readMixDiagram(candidate, candidate.value("duration").toDouble(), m_incomingDuration).isEmpty())
    reason = QStringLiteral("invalid comparison");
  else if (m_preparedStem && !djbeat::confirmedStem(candidate))
    reason = QStringLiteral("keep verified stem mix");
  else
    reason = mixcomparison::rejection(m_best, candidate, m_position(), m_auditions.checking());
  qInfo() << "AdaptiveMix: candidate" << m_attempt << candidate.value("mixMethod").toString()
          << "| cue pass" << candidate.value("cuePass").toInt()
          << "| stem options" << candidate.value("stageTrials").toInt()
          << "| timing checks" << candidate.value("timingChecks").toInt()
          << "| timing gain" << candidate.value("timingGain").toDouble()
          << "| reused stems" << candidate.value("reusedStems").toBool()
          << "| loop beats" << candidate.value("loopBeats").toInt()
          << "| donors" << candidate["donorOptions"].toInt()
          << "| kit/music offsets" << candidate["kitOffsetBeats"].toInt() << candidate["musicOffsetBeats"].toInt()
          << "| section" << candidate["exitSection"].toString() << "to" << candidate["entrySection"].toString()
          << "| shift" << candidate["sectionShift"].toDouble() << "of" << candidate["sectionChoices"].toInt()
          << "| fit" << candidate["phraseFit"].toDouble(.5) << "harmony" << candidate["phraseHarmony"].toDouble(.5)
          << "lyrics" << candidate["lyricSupport"].toBool()
          << "| trade" << candidate.value("tradePart").toString()
          << "| mashup" << candidate.value("hybrid").toBool()
          << "| semitones" << candidate.value("vocalShift").toInt()
          << "| sustained" << candidate.value("longestOverlap").toDouble()
          << "| merit" << mixcomparison::merit(candidate) << "| incumbent" << mixcomparison::merit(m_best);
  if (reason.isEmpty()) return true;
  decline(reason);
  return false;
}

void AdaptiveMixController::accept(const QJsonObject &header) {
  m_best = header;
  // A timing retry needs the exact preceding request in this worker.
  if (m_comparing) m_auditions.accepted(header);
  m_selectedPass = header["refinePass"].toInt(m_attempt);
  qInfo() << "AdaptiveMix: selected pass" << m_selectedPass << "| merit" << mixcomparison::merit(header);
  scheduleComparison();
}
