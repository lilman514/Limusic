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
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE. See the GNU Affero General Public License for more
 * details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with Orchard. If not, see <https://www.gnu.org/licenses/>.
 */

// Modified for Limusic's DJ queue on 2026-12-29.
#pragma once

#include "dj_prepared.h"
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QVariantList>
#include <functional>

class AppleMusic;
class CatalogSource;
class AuthManager;
class YouTubeProvider;

class BestMixController final : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
  Q_PROPERTY(bool sorting READ sorting NOTIFY changed)
  Q_PROPERTY(bool downloading READ downloading NOTIFY changed)
  Q_PROPERTY(int downloaded READ downloaded NOTIFY changed)
  Q_PROPERTY(int completed READ completed NOTIFY changed)
  Q_PROPERTY(int total READ total NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QVariantMap tempos READ tempos NOTIFY changed)
public:
  BestMixController(YouTubeProvider *provider, AuthManager *auth, QObject *parent = nullptr);
  ~BestMixController() override;
  bool busy() const { return m_busy; }
  bool sorting() const { return m_busy && !downloading(); }
  bool downloading() const { return m_busy && (!m_pending.isEmpty() || !m_active.isEmpty()); }
  int downloaded() const { return m_downloaded; }
  int completed() const { return m_completed; }
  int total() const { return m_total; }
  QString error() const { return m_error; }
  // Track id to detected BPM for the last sorted snapshot.
  QVariantMap tempos() const { return m_tempos; }
  QVariantList snapshot() const { return m_snapshot; }
  enum class Source { Library, LocalOnly };
  enum class Search { Quick, Preview, Collection, Buffered };
  bool auditioning() const { return !m_finalists.isEmpty(); }
  int auditionRound() const { return auditioning() ? m_finalists.first().round : 0; }
  void finishSearch();
  QString anchorId() const { return m_current.value("id").toString(); }
  bool djOrdering() const { return m_orderQueue; }
  bool djMeasured(int index) const { return m_measured.contains(index); }
  bool djAnchorMeasured() const { return djMeasured(0); }
  const QJsonArray &djClocks() const { return m_clocks; }
  const QJsonArray &djPairs() const { return m_pairs; }
  const djbeat::Plans &djPlans() const { return m_plans; }
  QSet<QString> djTried() const { return m_tried; }
  void setDjSkipped(const QSet<QString> &keys) { m_nextSkipped = keys; }
  QVariantList djDeferred() const { return m_deferred; }
  QString cachedAudio(const QString &id) const;
  void setAppleMusic(AppleMusic *account, CatalogSource *source);
  void orderQueue(const QVariantList &queue, const QVariantMap &current, Source source,
                  const std::function<QString(const QVariantMap &)> &offlineFile,
                  int intensity, const QString &quality);
  void start(const QVariantList &queue, const QVariantMap &current, int limit = 0,
             Source source = Source::Library, const QHash<QString, QString> &files = {},
             int intensity = -1, const QString &quality = {}, bool orderQueue = false,
             Search search = Search::Quick);
  void resetSession();
  void cancel();
signals:
  void changed();
  void orderReady(const QVariantList &snapshot, const QList<int> &order);
private:
  struct Job;
  void pump();
  void resolved(quint64 request, const QJsonValue &result);
  void failed(quint64 request);
  void abandonDownloads();
  void complete(Job *job, bool success);
  static double seconds(const QVariantMap &track);
  QString cachePath(const QString &id) const;
  void trimCache() const;
  void scan();
  void send(const QJsonObject &request);
  void compareFinalists();
  void nextAudition();
  QString djId(int index) const;
  void assess(const QJsonObject &result, const QByteArray &pcm);
  void publishSearch();
  void readResult();
  void closeWorker();
  void receive(const QJsonObject &batch);
  void appleOrder();
  void fail(const QString &message);
  void publish(const QList<int> &order);

  YouTubeProvider *m_provider;
  AuthManager *m_auth;
  QPointer<AppleMusic> m_account;
  QPointer<CatalogSource> m_catalog;
  QNetworkAccessManager m_network;
  QHash<quint64, Job *> m_resolving;
  QList<Job *> m_active;
  QList<QVariantMap> m_pending;
  QHash<QString, QString> m_files;
  QPointer<QProcess> m_worker;
  QByteArray m_output;
  QJsonObject m_response;
  qint64 m_payloadBytes{-1};
  QSet<int> m_measured;
  QSet<QString> m_submitted, m_waiting;
  QJsonArray m_pairs, m_clocks, m_durations;
  Search m_search{Search::Quick};
  struct Finalist {
    int index;
    QJsonObject best;
    int round{0};
  };
  QList<Finalist> m_finalists;
  djbeat::Plans m_plans;
  QSet<QString> m_tried, m_skipped, m_nextSkipped;
  QJsonObject m_partial;
  QSet<QString> m_partialIds;
  bool m_enough{false};
  QVariantList m_snapshot, m_deferred;
  QVariantMap m_current, m_tempos;
  QString m_cacheDir;
  QString m_quality{"high"};
  QString m_error;
  quint64 m_revision{0};
  quint64 m_pass{0};
  int m_intensity{50};
  int m_downloaded{0};
  int m_completed{0};
  int m_total{0};
  bool m_busy{false};
  bool m_scanning{false};
  bool m_fullQueue{false};
  bool m_orderQueue{false};
};
