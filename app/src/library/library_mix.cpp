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

#include "library_actions.h"

#include "auth/auth_manager.h"
#include "dj_set_store.h"
#include "playback/adaptive_mix/adaptive_mix_worker.h"
#include "playback/dj_beat_order.h"
#include "playback/dj_audition_score.h"
#include "playback/autoplay_select.h"
#include "playback/best_mix_controller.h"
#include "playback/playback_controller.h"
#include "providers/youtube/youtube_provider.h"
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <utility>

struct LibraryActions::DjScan final : QObject {
  DjScan(YouTubeProvider *provider, AuthManager *auth, QObject *parent)
      : QObject(parent), mix(provider, auth) {}
  BestMixController mix;
  QVariantList rows;
  QSet<int> firstMeasured;
  QTimer deadline;
  static constexpr int initial = 20;
  int skip = 0;
  int offset() const { return skip; }

  void start(PlaybackController *playback, int intensity, const QString &quality) {
    const auto batch = rows.mid(1 + offset(), offset() ? 18 : initial);
    const auto first = rows.first().toMap();
    QHash<QString, QString> files;
    for (int i = 0; i <= batch.size(); ++i) {
      const auto row = i ? batch.at(i - 1).toMap() : first;
      const auto path = playback->downloadedFileFor(row);
      const QFileInfo file(path);
      if (file.isAbsolute() && file.isFile() && !file.isSymLink() &&
          !QDir::fromNativeSeparators(path).startsWith("//") && QUrl::fromLocalFile(path).host().isEmpty())
        files.insert(row.value("id").toString(), path);
    }
    deadline.start(22000);
    const auto mode = first.value("djSingleSong").toBool() ? BestMixController::Search::Preview
                                                           : BestMixController::Search::Collection;
    mix.start(batch, first, 0, BestMixController::Source::Library, files, intensity, quality, false, mode);
  }
};

void LibraryActions::stopDjScan() {
  if (auto *scan = std::exchange(m_djScan, nullptr)) {
    scan->mix.cancel();
    scan->deleteLater();
  }
}

void LibraryActions::cancelMix() {
  m_mixRequest = 0;
  stopDjScan();
  m_mixSeedId.clear();
  m_mixSelection = {};
  m_mixPreview.clear();
  m_mixReady = 0;
  m_mixIntensity = -1;
  m_mixQuality.clear();
  m_mixStatus.clear();
  emit mixChanged();
}

void LibraryActions::resetDjRequests() {
  const auto requests = m_djRefills.values();
  m_djRefills.clear();
  m_djContinuation.clear();
  cancelMix();
  for (int request : requests) emit djCandidatesReady(request, {});
}

void LibraryActions::previewMix(const QVariantList &tracks, const QStringList &genres,
                                int limit, bool discover, bool singleSong) {
  cancelMix();
  m_mixSelection.requireStems = djbeat::canSeparate();
  if (singleSong && tracks.size() == 1)
    m_mixSeedId = tracks.constFirst().toMap().value("id").toString();
  if (appleMode() || !m_auth->isSignedIn() || m_auth->accountSwitching()) {
    m_mixStatus = tr("Sign in to YouTube Music to start an Auto Mix set.");
  } else if (singleSong && m_mixSeedId.isEmpty()) {
    m_mixStatus = tr("Choose a playable YouTube Music song.");
  } else if (genres.size() > 3) {
    m_mixStatus = tr("Choose up to three genres.");
  } else {
    m_mixTarget = qBound(2, limit, 100);
    m_mixDiscover = discover;
    const int candidates = qMin(100, m_mixTarget + qMin(m_mixTarget, 32));
    m_mixStatus = tracks.isEmpty() ? tr("Finding songs for your set…")
                                  : tr("Checking related songs and matching your likes…");
    m_mixRequest = m_provider->invoke("catalog.djCandidates", QJsonObject{
      {"session", m_auth->sessionObject()}, {"tracks", QJsonArray::fromVariantList(tracks)},
      {"genres", QJsonArray::fromStringList(genres)}, {"discover", discover},
      {"limit", m_mixTarget}, {"candidateLimit", candidates}, {"includeLikes", true}, {"singleSong", singleSong}});
    if (!m_mixRequest) m_mixStatus = tr("Couldn’t reach YouTube Music. Try again.");
    else QTimer::singleShot(30000, this, [this, request = m_mixRequest] {
      if (request == m_mixRequest)
        finishDjRequest(request, {}, tr("YouTube Music took too long. Try again."));
    });
  }
  emit mixChanged();
}

void LibraryActions::requestDjCandidates(const QVariantMap &seed, bool discover, int requestId) {
  const auto round = seed.value("djRound").toInt();
  const int breadth = qBound(0, seed.value("djBreadth").toInt(), 4);
  const int limit = 40 + 15 * breadth;
  if (!round) {
    m_djRefills.clear();
    m_djContinuation.clear();
  }
  if (!appleMode() && m_auth->isSignedIn() && !m_auth->accountSwitching() && m_djRefills.size() < 4) {
    const auto request = m_provider->invoke("catalog.djCandidates", QJsonObject{
      {"session", m_auth->sessionObject()}, {"seed", QJsonObject::fromVariantMap(djSets::metadata(seed))},
      {"anchors", QJsonArray::fromVariantList(seed.value("djAnchors").toList().mid(0, 5))},
      {"excludeIds", QJsonArray::fromStringList(seed.value("djSeen").toStringList().mid(0, 512))},
      {"singleSong", seed.value("djSingleSong").toBool()},
      {"genres", QJsonArray::fromStringList(seed.value("djGenres").toStringList().mid(0, 3))},
      {"discover", discover}, {"limit", limit}, {"candidateLimit", limit}, {"djBreadth", breadth},
      {"includeLikes", true}, {"djRound", round},
      {"withContinuation", true}, {"continuation", m_djContinuation}});
    if (request) {
      m_djRefills.insert(request, requestId);
      QTimer::singleShot(30000, this, [this, request] {
        if (m_djRefills.contains(request)) finishDjRequest(request, {});
      });
      return;
    }
  }
  emit djCandidatesReady(requestId, {});
}

bool LibraryActions::finishDjRequest(quint64 requestId, const QJsonValue &result, const QString &error) {
  if (!requestId || (requestId != m_mixRequest && !m_djRefills.contains(requestId))) return false;
  QVariantList rows;
  if (error.isEmpty() && m_auth->isSignedIn() && !appleMode()) {
    const auto songs = result.isArray() ? result.toArray() : result.toObject().value("tracks").toArray();
    for (const auto &entry : songs) {
      const auto row = entry.toObject().toVariantMap();
      if (requestId == m_mixRequest && !m_mixDiscover && row.value("djSource") == "suggestion" &&
          !row.value("djLiked").toBool()) continue;
      if (!row.isEmpty() && (requestId == m_mixRequest || !m_provider->unavailable(row))) rows.append(row);
    }
  }
  if (requestId == m_mixRequest) {
    m_mixRequest = 0;
    if (m_auth->accountSwitching()) { cancelMix(); return true; }
    rows = m_playback->djPreviewOrder(rows);
    if (error.isEmpty() && rows.size() >= 2 && AdaptiveMixWorker::installed())
      analyzeDjPreview(std::move(rows));
    else
      publishDjPreview(std::move(rows), error);
  } else {
    const auto request = m_djRefills.take(requestId);
    m_djContinuation = result.toObject().value("continuation").toString();
    emit djCandidatesReady(request, rows);
  }
  return true;
}

void LibraryActions::analyzeDjPreview(QVariantList rows) {
  if (m_playback->offlineMode()) return publishDjPreview(std::move(rows));
  // Analyze a bounded shortlist without replacing or pausing the current session.
  auto *scan = m_djScan = new DjScan(m_provider, m_auth, this);
  scan->rows = std::move(rows);
  m_mixIntensity = m_playback->adaptiveMix()->intensity();
  m_mixQuality = m_playback->youtubeQuality();
  connect(&scan->mix, &BestMixController::changed, scan, [this, scan] {
    if (m_djScan != scan || !scan->mix.busy()) return;
    if (scan->mix.auditioning()) {
      scan->deadline.stop();
      switch (scan->mix.auditionRound()) {
        case 2: m_mixStatus = tr("Comparing alternate entrances…"); break;
        case 3: m_mixStatus = tr("Checking instrumental loops and vocal timing…"); break;
        case 4: m_mixStatus = tr("Trying a different section of the song…"); break;
        default: m_mixStatus = tr("Comparing the best transitions with local AI stems…"); break;
      }
      emit mixChanged();
      return;
    }
    m_mixStatus = (scan->offset()
        ? tr("Widening the search · %1 of %2 tracks processed. This may download audio.")
        : tr("Auto Mix is checking the opening transition · %1 of %2 tracks processed. This may download audio."))
        .arg(scan->mix.downloaded()).arg(scan->mix.total());
    emit mixChanged();
  });
  scan->deadline.setSingleShot(true);
  connect(&scan->deadline, &QTimer::timeout, scan, [this, scan] {
    if (m_djScan != scan || !scan->mix.busy()) return;
    scan->mix.finishSearch();
    if (m_djScan == scan && !scan->mix.busy()) publishDjPreview(scan->rows);
  });
  connect(&scan->mix, &BestMixController::orderReady, scan, [this, scan] {
    if (m_djScan != scan || scan->mix.busy()) return;
    scan->deadline.stop();
    publishDjPreview(scan->rows);
  }, Qt::QueuedConnection);
  scan->start(m_playback, m_mixIntensity, m_mixQuality);
}

void LibraryActions::publishDjPreview(QVariantList rows, const QString &error) {
  if (appleMode() || !m_auth->isSignedIn() || m_auth->accountSwitching()) return cancelMix();
  QSet<int> measured;
  QJsonArray pairs, clocks;
  m_mixReady = 0;
  if (m_djScan && m_mixIntensity == m_playback->adaptiveMix()->intensity() &&
      m_mixQuality == m_playback->youtubeQuality()) {
    const auto &mix = m_djScan->mix;
    measured = m_djScan->firstMeasured;
    if (!mix.busy()) {
      if (mixStems()) {
        m_mixSelection.tried.unite(mix.djTried());
        m_mixSelection.plans = mix.djPlans();
      }
      // Both batches use slot zero for the seed. Keep all other indices in preview order.
      const int offset = m_djScan->offset();
      clocks = mix.djClocks();
      for (int i = 0; i < offset && !clocks.isEmpty(); ++i) clocks.insert(1, QJsonArray{});
      if (mix.djAnchorMeasured()) measured.insert(0);
      for (int i = 1; i + offset < rows.size(); ++i)
        if (mix.djMeasured(i)) measured.insert(i + offset);
      bool opening = false;
      for (const auto &item : mix.djPairs()) {
        auto edge = item.toArray();
        const int a = edge.at(0).toInt(-1), b = edge.at(1).toInt(-1);
        if (a < 0 || b < 1 || !mix.djMeasured(a) || !mix.djMeasured(b)) continue;
        const int from = a ? a + offset : 0, to = b + offset;
        edge[0] = from;
        edge[1] = to;
        if (!measured.contains(from) || !measured.contains(to) ||
            !djbeat::viable(edge, clocks, int(rows.size()) - 1) ||
            autoplay::isSameSong(rows.at(from).toMap(), rows.at(to).toMap())) continue;
        if (mixStems()) {
          const auto key = djbeat::planKey(rows.at(from).toMap().value("id").toString(),
                                           rows.at(to).toMap().value("id").toString());
          if (!djbeat::provenRemix(edge) || !m_mixSelection.plans.contains(key)) continue;
        }
        pairs.append(edge);
        if (!from) opening = true;
      }
      const bool single = !m_mixSeedId.isEmpty();
      const bool tryMore = single
          ? !opening && rows.first().toMap().value("id").toString() == m_mixSeedId &&
              measured.contains(0) && clocks.at(0).toArray().at(1).toDouble() > 0
          : mixStems() && pairs.isEmpty();
      if (!offset && tryMore && rows.size() > DjScan::initial + 1 && !m_playback->offlineMode()) {
        m_djScan->firstMeasured = std::move(measured);
        m_djScan->skip = DjScan::initial;
        m_djScan->mix.setDjSkipped(m_mixSelection.tried);
        qInfo() << "Playback: DJ preview widening | additional candidates"
                << qMin(18, int(rows.size()) - DjScan::initial - 1);
        m_djScan->start(m_playback, m_mixIntensity, m_mixQuality);
        return;
      }
    }
  }
  stopDjScan();
  if (!m_mixSeedId.isEmpty() && error.isEmpty() &&
      (rows.isEmpty() || rows.constFirst().toMap().value("id").toString() != m_mixSeedId)) {
    m_mixStatus = tr("The starting song is unavailable. Choose another song.");
  } else if (rows.size() >= 2) {
    const auto context = rows.constFirst().toMap();
    const bool collection = m_mixSeedId.isEmpty() && !context.value("djSingleSong").toBool();
    QList<int> ranked, openers{0};
    for (int i = 1; i < rows.size(); ++i) {
      ranked.append(i - 1);
      if (collection && rows.at(i).toMap().value("djSource") == context.value("djSource"))
        openers.append(i);
    }
    const auto route = djbeat::opening(ranked, pairs, clocks, qMin(6, m_mixTarget - 1), openers);
    m_mixReady = route.matches;
    QList<int> order = route.order.isEmpty() ? QList<int>{0} : route.order;
    const int opener = order.first();
    for (int i = 0; i < rows.size() && order.size() < m_mixTarget; ++i)
      if (!order.contains(i)) order.append(i);
    QVariantList picks, alternates;
    int analyzed = 0;
    for (const int i : order) {
      auto row = rows.at(i).toMap();
      if (opener != 0 && (i == 0 || i == opener)) {
        for (const auto key : {"djAnchors", "djSingleSong", "djGenres", "djConsidered"}) {
          if (i == opener && context.contains(key)) row.insert(key, context.value(key));
          if (i == 0) row.remove(key);
        }
      }
      row.remove("djEntry");
      row.remove("djExit");
      row.remove("djPreviewRemix");
      if (!picks.isEmpty() && picks.size() <= m_mixReady) {
        const int from = order.at(picks.size() - 1);
        for (const auto &item : pairs) {
          const auto edge = item.toArray();
          if (edge.at(0).toInt() == from && edge.at(1).toInt() == i && djbeat::provenRemix(edge))
            row.insert("djPreviewRemix", true);
        }
      }
      if (measured.contains(i)) ++analyzed;
      row.insert("djMeasured", measured.contains(i));
      picks.append(row);
    }
    for (int i = 0; i < rows.size() && alternates.size() < 32; ++i) {
      if (order.contains(i)) continue;
      auto row = rows.at(i).toMap();
      for (const auto key : {"djAnchors", "djSingleSong", "djGenres", "djReason", "djExcluded", "djConsidered",
                             "djAnalyzed", "djEntry", "djExit", "djMeasured", "djBeatmatches", "djAssessed", "djAlternates"})
        row.remove(key);
      alternates.append(row);
    }
    auto first = picks.constFirst().toMap();
    first.insert("djAnalyzed", analyzed);
    first.remove("djBeatmatches");
    first.remove("djAssessed");
    if (!alternates.isEmpty()) first.insert("djAlternates", alternates);
    qInfo() << "Playback: DJ preview | checked" << first.value("djConsidered", int(rows.size())).toInt()
            << "| candidates" << rows.size() << "| playable" << picks.size() << "| analyzed" << analyzed
            << "| verified opening" << m_mixReady << "| alternates" << alternates.size();
    picks[0] = first;
    m_mixPreview = std::move(picks);
    m_mixStatus.clear();
  } else {
    m_mixStatus = error.isEmpty()
        ? tr("Too few matches. Try allowing suggestions, removing a genre filter or choosing another source.")
        : error;
  }
  emit mixChanged();
}

bool LibraryActions::startDjPreview() {
  if (mixBusy() || m_mixPreview.size() < 2 || appleMode() || m_playback->offlineMode() ||
      !m_auth->isSignedIn() || m_auth->accountSwitching()) return false;
  const bool sameSettings = m_mixIntensity == m_playback->adaptiveMix()->intensity() &&
                            m_mixQuality == m_playback->youtubeQuality();
  if ((m_mixReady || mixStems()) && !sameSettings) {
    m_mixSelection = {};
    m_mixPreview.clear();
    m_mixReady = 0;
    m_mixStatus = tr("Mix settings changed. Run Find songs again to check the opening transition.");
    emit mixChanged();
    return false;
  }
  QSet<QString> previewed;
  if (!m_mixReady && sameSettings &&
      m_mixPreview.first().toMap().value("djMeasured").toBool()) {
    for (int i = 1; i < m_mixPreview.size(); ++i) {
      const auto row = m_mixPreview.at(i).toMap();
      if (row.value("djMeasured").toBool()) previewed.insert(row.value("id").toString());
    }
  }
  return m_playback->startPreparedDjSession(m_mixPreview, m_mixDiscover, false, m_mixReady, previewed,
                                            m_mixSelection);
}

void LibraryActions::removeMixTrack(int index) {
  if (index < 0 || index >= m_mixPreview.size() || mixBusy()) return;
  if (index == 0 && !m_mixSeedId.isEmpty()) return;
  const auto first = m_mixPreview.constFirst().toMap();
  const auto removed = m_mixPreview.takeAt(index).toMap();
  m_mixReady = qMin(m_mixReady, qMax(0, index - 1));
  if (!m_mixReady) {
    m_mixSelection.plans.clear();
    for (auto &item : m_mixPreview) {
      auto row = item.toMap();
      row.remove("djPreviewRemix");
      item = row;
    }
  }
  auto excluded = first.value("djExcluded").toStringList();
  excluded.append(removed.value("id").toString());
  if (!m_mixPreview.isEmpty()) {
    auto next = m_mixPreview.constFirst().toMap();
    for (const auto key : {"djAnchors", "djSingleSong", "djGenres", "djConsidered", "djAlternates"})
      if (first.contains(key)) next.insert(key, first.value(key));
    next.insert("djExcluded", excluded);
    next.insert("djAnalyzed", qMax(0, first.value("djAnalyzed").toInt() - int(removed.value("djMeasured").toBool())));
    next.remove("djBeatmatches");
    next.remove("djAssessed");
    m_mixPreview[0] = next;
  }
  emit mixChanged();
}

QString LibraryActions::djDirectory() const {
  if (appleMode() || !m_auth->isSignedIn()) return {};
  // A channel identifier is stable across sign-ins. Never derive paths from cookies.
  auto identity = m_auth->dataSyncId().trimmed();
  if (identity.isEmpty()) identity = m_auth->userHandle().trimmed().toCaseFolded();
  if (identity.isEmpty()) identity = m_auth->userEmail().trimmed().toCaseFolded();
  const auto root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
  if (identity.isEmpty() || root.isEmpty()) return {};
  const auto folder = QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex();
  return root + "/dj-sets/" + QString::fromLatin1(folder);
}

void LibraryActions::syncDjSets() {
  const auto directory = djDirectory();
  if (directory == m_djDirectory) return;
  const bool changedAccount = !m_djDirectory.isEmpty();
  m_djDirectory = directory;
  m_savedDjSets = djSets::list(directory);
  if (changedAccount) resetDjRequests();
  emit savedDjSetsChanged();
}

QVariantList LibraryActions::djSetTracks(const QString &id) const {
  if (m_auth->accountSwitching() || m_djDirectory != djDirectory()) return {};
  return djSets::tracks(m_djDirectory, id);
}

bool LibraryActions::saveDjSet(const QString &title, const QVariantList &tracks) {
  if (m_djDirectory.isEmpty() || m_auth->accountSwitching() || m_djDirectory != djDirectory()) {
    emit noticeRequested(tr("Wait for your YouTube Music profile to load before saving a set."));
    return false;
  }
  const auto summary = djSets::save(m_djDirectory, title, tracks);
  if (summary.isEmpty()) {
    emit noticeRequested(tr("Couldn’t save this Auto Mix set on this device."));
    return false;
  }
  m_savedDjSets.prepend(summary);
  emit savedDjSetsChanged();
  return true;
}

bool LibraryActions::deleteDjSet(const QString &id) {
  if (m_auth->accountSwitching() || m_djDirectory != djDirectory() || !djSets::remove(m_djDirectory, id)) {
    emit noticeRequested(tr("Couldn’t delete this Auto Mix set from this device."));
    return false;
  }
  m_savedDjSets.removeIf([&id](const QVariant &row) { return row.toMap().value("id") == id; });
  emit savedDjSetsChanged();
  return true;
}
