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
#pragma once
#include "adaptive_mix_worker.h"
#include "mix_comparison.h"
#include <QJsonObject>
#include <QJsonArray>
#include <functional>
#include <utility>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

namespace djbeat { struct Prepared; }

// Owns preparation only. AudioPipeline owns the audible sample clock.
class AdaptiveMixController final : public QObject {
  Q_OBJECT
  // Reads "standard" while unavailable; the saved choice returns afterwards.
  Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
  Q_PROPERTY(bool available READ available NOTIFY modeChanged)
  Q_PROPERTY(bool requested READ requested NOTIFY modeChanged)
  Q_PROPERTY(QString mixStyleChoice READ mixStyleChoice WRITE setMixStyleChoice NOTIFY optionsChanged)
  Q_PROPERTY(int intensity READ intensity WRITE setIntensity NOTIFY optionsChanged)
  Q_PROPERTY(bool previewPair READ previewPair NOTIFY changed)
  Q_PROPERTY(QString explanation READ explanation NOTIFY changed)
  Q_PROPERTY(double bassSwap READ bassSwap NOTIFY changed)
  Q_PROPERTY(double measuredOverlap READ measuredOverlap NOTIFY changed)
  Q_PROPERTY(QVariantMap mixDiagram READ mixDiagram NOTIFY changed)
  Q_PROPERTY(QVariantList waveform READ waveform NOTIFY changed)
  Q_PROPERTY(QString pairChoice READ pairChoice WRITE setPairChoice NOTIFY changed)
  Q_PROPERTY(bool hasPair READ hasPair NOTIFY changed)
  Q_PROPERTY(double preparedStart READ outgoingStart NOTIFY changed)
  Q_PROPERTY(bool refining READ refining NOTIFY changed)
  Q_PROPERTY(QString comparisonStage READ comparisonStage NOTIFY comparisonStageChanged)
  Q_PROPERTY(int refinementPass READ refinementPass NOTIFY changed)
  Q_PROPERTY(bool locked READ locked NOTIFY changed)
  Q_PROPERTY(bool preparing READ preparing NOTIFY changed)
  Q_PROPERTY(QString status READ status NOTIFY changed)
  Q_PROPERTY(bool ready READ ready NOTIFY changed)
  Q_PROPERTY(QString mixStyle READ mixStyle NOTIFY changed)
  Q_PROPERTY(double mixBpm READ mixBpm NOTIFY changed)
public:
  explicit AdaptiveMixController(QObject *parent = nullptr);
  ~AdaptiveMixController() override;
  QString mode() const {
    if (!m_available) return QStringLiteral("standard");
    return m_djMode ? QStringLiteral("adaptive") : m_mode;
  }
  void setDjMode(bool active);
  using LineTimings = std::function<QJsonArray(const QString &)>;
  void setLineTimings(LineTimings read) { m_lineTimings = std::move(read); }
  void setMode(const QString &mode);
  bool available() const { return m_available; }
  bool requested() const { return m_djMode || m_mode == QStringLiteral("adaptive"); }
  // Qobuz streams aren't analysed, so playback turns adaptive mix off while it's on.
  void setAvailable(bool available);
  bool enabled() const { return mode() == QStringLiteral("adaptive"); }
  QString mixStyleChoice() const { return m_djMode ? QStringLiteral("dj") : m_choice; }
  void setMixStyleChoice(const QString &choice);
  int intensity() const { return m_intensity; }
  void setIntensity(int value);
  bool previewPair() const { return m_previewPair; }
  QString explanation() const { return m_explanation; }
  double bassSwap() const { return m_bassSwap; }
  double measuredOverlap() const { return ready() ? m_measuredOverlap : -1.; }
  QVariantMap mixDiagram() const { return m_mixDiagram; }
  QVariantList waveform() const { return m_waveform; }
  QString pairChoice() const { return m_pairChoice; }
  bool hasPair() const { return !m_pair.isEmpty(); }
  void setPairChoice(const QString &value);
  QString status() const { return m_status; }
  bool ready() const { return !m_pcm.isEmpty(); }
  // Listener-facing name of the rendered strategy; empty until a render is ready.
  QString mixStyle() const;
  double mixBpm() const { return ready() ? m_bpm : 0.0; }
  bool earlyBeatmatch() const { return ready() && m_earlyBeatmatch; }
  QVariantMap djExit() const { return m_djExit; }
  QVariantMap djEntry() const { return m_djEntry; }
  double outgoingStart() const { return m_outgoingStart; }
  // Incoming media time where the overlap starts; the handoff lands on the planned resume.
  double incomingCue() const { return m_incomingCue; }
  double duration() const { return m_duration; }
  const QByteArray &pcm() const { return m_pcm; }
  using Position = std::function<double()>;
  void setPlaybackPosition(Position read) { m_position = std::move(read); }
  bool refining() const { return ready() && !m_request.isEmpty() && !m_locked; }
  QString comparisonStage() const;
  int refinementPass() const { return m_selectedPass; }
  bool locked() const { return m_locked; }
  Q_INVOKABLE void lockPlan();
  void guardCue(double position);
  bool preparing() const { return m_preparing; }
  bool standardFallback() const { return m_failed; }
  QString pair() const { return m_pair; }
  void prepare(const QString &pair, const QUrl &outgoing, const QUrl &incoming,
               double duration, double position, const QVariantMap &currentTrack,
               const QVariantMap &nextTrack, int fadeSeconds,
               bool albumSequential, bool avoidStemExchange = false,
               const djbeat::Prepared *prepared = nullptr);
  void failPair(const QString &pair, const QString &message);
  void clear();
signals:
  void changed();
  void comparisonStageChanged();
  void modeChanged();
  void optionsChanged();
  void replanRequested();

private:
  void resetSearch();
  void scheduleComparison();
  void compareNext();
  void decline(const QString &reason);
  bool prefer(const QJsonObject &candidate);
  void accept(const QJsonObject &header);
  void fail(const QString &message);
  void receive(const QJsonObject &header, const QByteArray &pcm);
  bool m_djMode{false};
  QVariantMap m_djExit, m_djEntry;
  bool m_earlyBeatmatch{false};
  QString m_choice;
  int m_intensity{50};
  bool m_previewPair{false};
  bool m_preparedStem{false};
  double m_bassSwap{0};
  QString m_explanation;
  double m_measuredOverlap{-1.};
  QVariantMap m_mixDiagram;
  QVariantList m_waveform;
  QString m_pairChoice{"auto"};
  QString m_mode;
  QString m_status;
  QString m_pair;
  QString m_label; // "Outgoing -> Incoming" titles for logs.
  QString m_strategy;
  QString m_technique;
  QString m_mixMethod;
  double m_bpm{0};
  QByteArray m_pcm;
  LineTimings m_lineTimings;
  AdaptiveMixWorker m_worker;
  Position m_position;
  QTimer m_compareTimer;
  QJsonObject m_request, m_best;
  mixcomparison::Auditions m_auditions;
  int m_attempt{0}, m_selectedPass{0};
  bool m_comparing{false}, m_locked{false};
  QString m_outgoingId, m_incomingId;
  double m_outgoingDuration{0};
  double m_incomingDuration{0};
  bool m_available = AdaptiveMixWorker::installed();
  bool m_preparing{false};
  bool m_failed{false};
  double m_outgoingStart{0};
  double m_incomingCue{0};
  double m_duration{0};
};
