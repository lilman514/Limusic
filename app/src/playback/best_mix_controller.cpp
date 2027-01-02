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
#include "best_mix_controller.h"
#include "auth/auth_manager.h"
#include "local/local_track.h"
#include "playback_helpers.h"
#include "stream_download.h"
#include "providers/youtube/youtube_provider.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <utility>

struct BestMixController::Job final : QObject {
  explicit Job(const QVariantMap &track, QObject *parent) : QObject(parent), track(track) {}
  QVariantMap track;
  quint64 request{0};
  StreamDownload *download{nullptr};
};

double BestMixController::seconds(const QVariantMap &track) {
  const double direct = track.value("durationSeconds").toDouble();
  if (direct > 0) return direct;
  const auto parts = track.value("duration").toString().split(':');
  double result = 0;
  for (int i = 0; i < parts.size(); ++i) {
    bool valid = false;
    const int n = parts.at(i).toInt(&valid);
    if (!valid || n < 0 || (i > 0 && n >= 60)) return 0;
    result = result * 60 + n;
  }
  return result;
}

BestMixController::BestMixController(YouTubeProvider *provider, AuthManager *auth, QObject *parent)
    : QObject(parent), m_provider(provider), m_auth(auth) {
  const QDir cacheRoot(QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
  m_cacheDir = cacheRoot.filePath("limusic-dj-audio");
  QDir().mkpath(m_cacheDir);
  connect(provider, &YouTubeProvider::resultReady, this, &BestMixController::resolved);
  connect(provider, &YouTubeProvider::requestFailed, this,
          [this](quint64 id, const QString &) { failed(id); });
}
BestMixController::~BestMixController() {
  cancel();
  closeWorker();
}

QString BestMixController::cachePath(const QString &id) const {
  const auto key = m_quality.toUtf8() + ':' + id.toUtf8();
  const auto hash = QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex();
  return QDir(m_cacheDir).filePath(QString::fromLatin1(hash) + ".audio");
}

QString BestMixController::cachedAudio(const QString &id) const {
  const QFileInfo cached(cachePath(id));
  if (!cached.isFile() || cached.isSymLink() || cached.size() < 1 || cached.size() > 24 * 1024 * 1024)
    return {};
  return cached.absoluteFilePath();
}

void BestMixController::trimCache() const {
  const QDir dir(m_cacheDir);
  const auto files = dir.entryInfoList({"*.audio"}, QDir::Files | QDir::NoSymLinks, QDir::Time);
  // Avoid re-fetching the same outgoing song on every widening pass.
  const auto anchor = cachePath(anchorId());
  qint64 retained = QFileInfo(anchor).size();
  for (const auto &file : files) {
    if (file.absoluteFilePath() == anchor) continue;
    retained += file.size();
    if (retained > 256LL * 1024 * 1024) QFile::remove(file.absoluteFilePath());
  }
}

void BestMixController::abandonDownloads() {
  m_resolving.clear();
  m_pending.clear();
  m_waiting.clear();
  for (Job *job : std::as_const(m_active)) {
    if (job->download) job->download->abort();
    job->deleteLater();
  }
  m_active.clear();
}

void BestMixController::cancel() {
  ++m_revision;
  const bool notify = std::exchange(m_busy, false);
  if (m_scanning) closeWorker();
  m_finalists.clear();
  m_plans.clear();
  m_tried.clear();
  m_skipped.clear();
  m_partial = {};
  m_partialIds.clear();
  abandonDownloads();
  if (notify) emit changed();
}

void BestMixController::resetSession() {
  m_nextSkipped.clear();
  cancel();
  closeWorker();
  m_pairs = {};
  m_clocks = {};
  m_durations = {};
  m_measured.clear();
  m_deferred.clear();
  m_files.clear();
  m_snapshot.clear();
  m_current.clear();
  m_tempos.clear();
  m_error.clear();
  m_orderQueue = false;
  emit changed();
}

void BestMixController::orderQueue(const QVariantList &queue, const QVariantMap &current, Source source,
                                   const std::function<QString(const QVariantMap &)> &offlineFile,
                                   int intensity, const QString &quality) {
  QHash<QString, QString> files;
  const auto upcoming = queue.mid(0, 50);
  for (const auto &value : QVariantList{current} + upcoming) {
    const auto track = value.toMap();
    if (local::isLocalTrack(track) || isAppleTrack(track) || !offlineFile) continue;
    const QString path = offlineFile(track);
    if (!path.isEmpty()) files.insert(track.value("id").toString(), path);
  }
  start(upcoming, current, 0, source, files, intensity, quality, true);
}

void BestMixController::start(const QVariantList &queue, const QVariantMap &current, int limit,
                              Source source, const QHash<QString, QString> &files, int intensity,
                              const QString &quality, bool orderQueue, Search search) {
  const auto skip = std::exchange(m_nextSkipped, {});
  cancel();
  m_skipped = skip;
  m_snapshot = queue.mid(0, limit > 0 ? std::min(limit, 50) : 50);
  m_current = current;
  m_fullQueue = orderQueue;
  m_search = search;
  m_enough = false;
  m_orderQueue = orderQueue && intensity >= 0 && !isAppleTrack(current);
  m_intensity = intensity < 0 ? 50 : std::min(intensity, 100);
  m_quality = quality == "saver" || quality == "normal" ? quality : QStringLiteral("high");
  m_files.clear();
  m_submitted.clear();
  m_pairs = {};
  m_clocks = {};
  m_durations = {};
  m_measured.clear();
  m_deferred.clear();
  m_tempos.clear();
  m_error.clear();
  m_total = m_completed = m_downloaded = 0;
  m_busy = true;
  if (isAppleTrack(current)) {
    appleOrder();
    return;
  }

  QSet<QString> seen;
  for (const auto &item : QVariantList{current} + m_snapshot) {
    const auto track = item.toMap();
    const auto id = track.value("id").toString();
    const double duration = seconds(track);
    if (id.isEmpty() || seen.contains(id) || spokenOrLive(track) || isAppleTrack(track) ||
        (duration < 45 && !(duration == 0 && id == anchorId())) || duration > 900) continue;
    seen.insert(id);
    const bool local = local::isLocalTrack(track);
    QString path = files.value(id);
    if (path.isEmpty() && local) path = track.value("localPath").toString();
    const QFileInfo file(path);
    if (!path.isEmpty() && file.isAbsolute() && !QDir::fromNativeSeparators(path).startsWith("//") &&
        file.isFile() && !file.isSymLink() && QUrl::fromLocalFile(path).host().isEmpty()) {
      m_files.insert(id, file.absoluteFilePath());
    } else if (!local) {
      const auto cached = cachedAudio(id);
      if (!cached.isEmpty()) m_files.insert(id, cached);
      else if (source == Source::Library) {
        m_pending.append(track);
        m_waiting.insert(id);
      }
    }
  }
  m_total = seen.size();
  m_downloaded = m_total - m_pending.size();
  emit changed();
  pump();
}

void BestMixController::pump() {
  if (!m_busy || auditioning()) return;
  while (m_active.size() < 6 && !m_pending.isEmpty()) {
    auto *job = new Job(m_pending.takeFirst(), this);
    m_active.append(job);
    job->request = m_provider->invoke("playback.resolve", QJsonObject{
        {"track", QJsonObject::fromVariantMap(job->track)},
        {"session", m_auth->sessionObject()}, {"streamQuality", m_quality}});
    m_resolving.insert(job->request, job);
    QTimer::singleShot(15000, job, [this, job] {
      if (m_resolving.value(job->request) == job) failed(job->request);
    });
  }
  if (m_scanning) return;
  if (!m_partial.isEmpty() && !downloading() && m_files.size() == m_submitted.size())
    return finishSearch();
  // Live sets can start with a verified opening while the remaining songs are still resolving.
  if (downloading() && (m_fullQueue || !m_files.contains(anchorId()) ||
                        m_files.size() < m_submitted.size() + 4)) return;
  if (m_files.isEmpty()) {
    fail(tr("No playable songs are available for Auto Mix."));
    return;
  }
  scan();
}

void BestMixController::complete(Job *job, bool success) {
  if (!m_active.removeOne(job)) return;
  m_resolving.remove(job->request);
  const auto id = job->track.value("id").toString();
  m_waiting.remove(id);
  if (success) m_files.insert(id, cachePath(id));
  job->deleteLater();
  ++m_downloaded;
  emit changed();
  pump();
}

void BestMixController::resolved(quint64 request, const QJsonValue &result) {
  Job *job = m_resolving.take(request);
  if (!job || !m_busy) return;
  job->download = new StreamDownload(&m_network, result.toObject(),
                                     cachePath(job->track.value("id").toString()),
                                     24LL * 1024 * 1024, job);
  connect(job->download, &StreamDownload::finished, this, [this, job](bool ok) { complete(job, ok); });
  job->download->start();
}

void BestMixController::failed(quint64 request) {
  Job *job = m_resolving.take(request);
  if (job && m_busy) complete(job, false);
}
