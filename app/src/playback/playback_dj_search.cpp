// SPDX-License-Identifier: AGPL-3.0-or-later
#include "playback_controller.h"
#include "auth/auth_manager.h"
#include "dj_identity.h"
#include "dj_beat_order.h"
#include "playback_helpers.h"
#include "providers/youtube/youtube_provider.h"
#include <QFileInfo>
#include <QTimer>
#include <algorithm>
#include <limits>
#include <utility>

namespace {
constexpr int ahead = 8;
constexpr int reuseLimit = 16;
constexpr int compareInterval = 60000;
constexpr int compareBatch = 2;
constexpr int compareCached = 6;
QString songId(const QVariantMap &track) { return track.value("id").toString(); }
int nextTicket(int &serial) {
  if (serial == std::numeric_limits<int>::max()) serial = 0;
  return ++serial;
}
}

void PlaybackController::addDjCandidates(const QVariantList &tracks) {
  if (!djSessionActive() || m_dj.frozen) return;
  djidentity::Songs occupied;
  if (!m_switchingTrack) {
    occupied.add(m_cyclePlayed);
    occupied.add(m_history);
    occupied.insert(m_track);
    occupied.add(m_queue);
    occupied.insert(m_dj.pending.value("to").toMap());
    if (m_bestMix.busy()) occupied.add(m_bestMix.snapshot());
  }
  occupied.add(m_dj.pool);
  occupied.add(m_dj.standby);
  occupied.add(m_dj.reserve);
  occupied.insert(m_dj.contender.song);
  for (const auto &entry : tracks) {
    if (m_dj.pool.size() >= 150) break;
    auto track = sanitizeTrack(entry.toMap());
    const auto id = songId(track);
    const auto type = track.value("type").toString();
    if (id.isEmpty() || m_dj.seen.contains(id) || isAppleTrack(track) || local::isLocalTrack(track) ||
        (type != "song" && type != "track" && type != "video") || m_provider->unavailable(track) ||
        (!m_dj.discover && track.value("djSource") == "suggestion" && !track.value("djLiked").toBool())) continue;
    m_dj.seen.insert(id);
    if (!occupied.insert(track)) continue;
    track.remove("djExplicitReplay");
    for (const auto key : {"autoplayGenerated","djAnchors","djSingleSong","djGenres","djExcluded","djAlternates",
                            "djMeasured","djEntry","djExit","djBeatmatches","djAnalyzed","djAssessed","djConsidered"})
      track.remove(key);
    m_dj.pool.append(track);
  }
}

void PlaybackController::scheduleDjSearch(int delay) {
  if (!djSessionActive() || m_dj.frozen || m_dj.waitingForEnd || m_dj.retry) return;
  const int ticket = m_dj.retry = nextTicket(m_djSerial);
  m_dj.backgroundRetry = m_queue.size() >= ahead;
  QTimer::singleShot(delay, this, [this, ticket] {
    if (m_dj.retry != ticket) return;
    m_dj.retry = 0;
    refillDjQueue();
  });
}

void PlaybackController::acceptDjCandidates(int request, const QVariantList &tracks) {
  if (!djSessionActive() || !request || m_dj.request != request) return;
  m_dj.request = 0;
  addDjCandidates(tracks);
  if (!m_dj.mixAnchor.isEmpty()) return;
  if (m_dj.pool.isEmpty()) {
    m_dj.breadth = std::min(4, m_dj.breadth + 1);
    if (m_queue.size() >= ahead) {
      m_dj.status = m_dj.contender.song.isEmpty() ? tr("%1 up next · Searching again soon").arg(m_queue.size())
                                                  : tr("%1 up next · Next match ready").arg(m_queue.size());
      scheduleDjSearch(compareInterval);
    } else {
      m_dj.status = m_queue.isEmpty() ? tr("No new matches yet · Searching again soon")
                                     : tr("%1 up next · Searching again soon").arg(m_queue.size());
      scheduleDjSearch(std::min(30000, 1500 * (1 << std::min(5, m_dj.misses++))));
    }
    emit djSessionChanged();
  } else {
    refillDjQueue();
  }
}

void PlaybackController::refillDjQueue() {
  if (!djSessionActive() || m_dj.frozen || remoteActive() || m_auth->accountSwitching() ||
      m_track.isEmpty() || m_dj.waitingForEnd) return;
  const bool full = m_queue.size() >= ahead;
  if (!full && m_dj.backgroundRetry) m_dj.retry = 0;
  if (m_dj.retry || (!m_dj.mixAnchor.isEmpty() && (full || m_dj.contender.song.isEmpty()))) return;
  if (!m_loading && !m_waitingForAutoplay && m_player &&
      m_player->playbackState() == QMediaPlayer::PausedState) {
    m_dj.status = tr("Auto Mix search resumes with playback");
    emit djSessionChanged();
    return;
  }
  auto anchor = m_queue.isEmpty() ? m_track : m_queue.last().toMap();
  if (m_queue.isEmpty() && !m_loading && duration() > 0. && anchor.value("durationSeconds").toDouble() <= 0.)
    anchor.insert("durationSeconds", duration());
  const bool online = m_auth->isSignedIn() && !offlineMode() && !local::isLocalTrack(anchor);
  auto &nextMatch = m_dj.contender;
  if (!nextMatch.song.isEmpty() && (nextMatch.anchor != songId(anchor) ||
      !nextMatch.settings.matches(youtubeQuality(), m_adaptiveMix.intensity()))) m_dj.recycleContender();
  if (m_queue.isEmpty() && !m_loading && duration() > 0. && duration() - position() <= 65.)
    m_dj.breadth = 4;
  djidentity::Songs played, blocked;
  played.add(m_cyclePlayed);
  played.add(m_history);
  blocked.insert(m_track);
  blocked.add(m_queue);
  blocked.insert(m_dj.pending.value("to").toMap());
  QVariantList batch;
  const auto eligible = [&](const QVariantMap &row) {
    const auto id = songId(row);
    const djidentity::Song song(row);
    return !id.isEmpty() && !m_provider->unavailable(row) && !(m_slop.skips() && m_slop.isFlagged(id)) &&
           !m_dj.rejected.contains(songId(anchor) + '\n' + id) &&
           (row.value("djExplicitReplay").toBool() || !played.contains(song)) && blocked.insert(song);
  };
  // A private match never edits the promised queue. Recheck eligibility at promotion.
  if (!nextMatch.song.isEmpty()) {
    if ((!online && !local::isLocalTrack(nextMatch.song) && downloadedFileFor(nextMatch.song).isEmpty()) ||
        !eligible(nextMatch.song)) {
      nextMatch = {};
    } else if (!full && (!nextMatch.comparing || m_queue.size() < 2 || m_dj.pool.isEmpty())) {
      if (!m_dj.mixAnchor.isEmpty()) {
        m_dj.mixAnchor.clear();
        m_dj.pool = m_bestMix.snapshot() + m_dj.pool;
        m_bestMix.cancel();
      }
      const bool first = m_queue.isEmpty();
      nextMatch.song.remove("djExplicitReplay");
      m_queue.append(nextMatch.song);
      m_orderedQueue.append(nextMatch.song);
      djQueueExtended(first);
      return;
    }
  }
  if (!m_dj.mixAnchor.isEmpty()) return;
  const int limit = full ? compareBatch : m_dj.sampleSize();
  auto remaining = m_dj.pool.size();
  while (remaining-- > 0 && batch.size() < limit) {
    const auto row = m_dj.pool.takeFirst().toMap();
    if (!online && !local::isLocalTrack(row) && downloadedFileFor(row).isEmpty()) {
      m_dj.pool.append(row);
      continue;
    }
    if (eligible(row)) batch.append(row);
  }
  if (!batch.isEmpty()) {
    // A new song can bridge two earlier candidates. Reuse measurements without fetching those songs again.
    const bool sameQuality = m_dj.scanSettings.quality == youtubeQuality();
    const auto cached = [&](const QVariantMap &row) {
      return local::isLocalTrack(row) || !downloadedFileFor(row).isEmpty() ||
          (online && sameQuality && !m_bestMix.cachedAudio(songId(row)).isEmpty());
    };
    int reused = 0;
    // Leave room in the buffered sample for the anchor and both fresh songs.
    if (full) {
      int budget = 32;
      for (auto it = m_dj.pool.begin(); it != m_dj.pool.end() && reused < compareCached && budget-- > 0;) {
        const auto row = it->toMap();
        if (!cached(row)) { ++it; continue; }
        it = m_dj.pool.erase(it);
        if (!eligible(row)) continue;
        batch.append(row);
        ++reused;
      }
    }
    while (!m_dj.standby.isEmpty() && reused < (full ? compareCached : reuseLimit)) {
      const auto row = m_dj.standby.takeFirst().toMap();
      if (!cached(row) || !eligible(row)) continue;
      batch.append(row);
      ++reused;
    }
    startDjBestMix(anchor, batch);
    if (online && !full && m_dj.breadth && m_dj.pool.size() < 34 &&
        !m_dj.request && m_dj.mixAnchor == songId(anchor)) requestMoreDjSongs(anchor);
    return;
  }
  if (!full && nextMatch.comparing) {
    nextMatch.comparing = false;
    scheduleDjSearch(0);
    return;
  }
  if (!online) {
    m_dj.status = nextMatch.song.isEmpty() ? tr("No more compatible songs available offline")
                                            : tr("%1 up next · Next match ready").arg(m_queue.size());
    m_waitingForAutoplay = false;
    emit djSessionChanged();
    return;
  }
  m_dj.status = full ? tr("%1 up next · Finding more songs").arg(m_queue.size())
                     : tr("Looking for more songs that fit this set…");
  emit djSessionChanged();
  if (!m_dj.request) requestMoreDjSongs(anchor);
}

void PlaybackController::requestMoreDjSongs(const QVariantMap &anchor) {
  const int request = m_dj.request = nextTicket(m_djSerial);
  auto seed = sanitizeTrack(anchor);
  seed.insert(m_dj.refillContext);
  seed.insert("djRound", m_dj.round++);
  seed.insert("djBreadth", m_dj.breadth);
  seed.insert("djSeen", QStringList(m_dj.seen.cbegin(), m_dj.seen.cend()).mid(0, 512));
  QTimer::singleShot(30000, this, [this, request] { acceptDjCandidates(request, {}); });
  if (m_dj.request == request) emit needDjCandidates(seed, m_dj.discover, request);
}

void PlaybackController::startDjBestMix(const QVariantMap &anchor, const QVariantList &batch) {
  m_dj.mixAnchor = songId(anchor);
  m_dj.scanSettings = {youtubeQuality(), m_adaptiveMix.intensity()};
  QHash<QString, QString> files;
  auto localFile = [&](const QVariantMap &song) {
    const QFileInfo file(local::isLocalTrack(song) ? song.value("localPath").toString() : downloadedFileFor(song));
    if (file.isAbsolute() && file.isFile() && !file.isSymLink() && !file.filePath().startsWith("//"))
      files.insert(songId(song), file.absoluteFilePath());
  };
  localFile(anchor);
  for (const auto &item : batch) localFile(item.toMap());
  const bool online = m_auth->isSignedIn() && !offlineMode() && !local::isLocalTrack(anchor) &&
      std::none_of(batch.cbegin(), batch.cend(), [](const QVariant &v) { return local::isLocalTrack(v.toMap()); });
  const int fresh = std::count_if(batch.cbegin(), batch.cend(), [&](const QVariant &v) {
    return !m_dj.checked.contains(songId(v.toMap()));
  });
  const auto progress = m_dj.checked.isEmpty() ? tr("Checking %1 songs for an early beatmatch…").arg(batch.size())
      : tr("%1 checked · Widening search by %2 songs…").arg(m_dj.checked.size()).arg(fresh);
  if (m_queue.size() >= ahead)
    m_dj.status = tr("%1 up next · Comparing more mixes").arg(m_queue.size());
  else if (m_queue.isEmpty() && m_dj.reserve.size() == 2 && m_dj.breadth >= 2)
    m_dj.status = tr("Pair ready after this song · Checking %1 more for an earlier mix").arg(fresh);
  else
    m_dj.status = m_queue.isEmpty() ? progress : tr("%1 verified up next · Checking %2 more").arg(m_queue.size()).arg(fresh);
  qInfo() << "Playback: DJ Auto Mix started | candidates" << batch.size() << "| new" << fresh
          << "| checked" << m_dj.checked.size() << "| queued" << m_queue.size();
  const bool urgent = m_queue.isEmpty() && (m_loading || duration() - position() <= 65.);
  m_bestMix.start(batch, anchor, 0, online ? BestMixController::Source::Library
                                        : BestMixController::Source::LocalOnly, files, m_dj.scanSettings.intensity,
      m_dj.scanSettings.quality, false, urgent ? BestMixController::Search::Quick
                                              : BestMixController::Search::Buffered);
  emit djSessionChanged();
}

void PlaybackController::acceptDjOrder(const QVariantList &batch, const QList<int> &order, const QJsonArray &pairs) {
  if (!djSessionActive() || m_dj.frozen || m_dj.mixAnchor.isEmpty() || batch != m_bestMix.snapshot()) return;
  const auto anchor = std::exchange(m_dj.mixAnchor, {});
  if (anchor != songId(m_queue.isEmpty() ? m_track : m_queue.last().toMap()) ||
      !m_dj.scanSettings.matches(youtubeQuality(), m_adaptiveMix.intensity())) {
    m_dj.pool = batch + m_dj.pool;
    scheduleDjSearch(0);
    return;
  }
  const auto &clocks = m_bestMix.djClocks();
  m_dj.pool = m_bestMix.djDeferred() + m_dj.pool;
  const int before = int(m_queue.size());
  const bool full = before >= ahead;
  const bool layered = !before && std::any_of(pairs.cbegin(), pairs.cend(), [](const QJsonValue &edge) {
    return edge.toArray().size() >= 11;
  });
  // Give each subsequent tail its own audition once there is a playable opening.
  const int horizon = before ? 1 : (layered ? 2 : ahead);
  const auto path = djbeat::chain(order, pairs, clocks, horizon);
  djidentity::Songs played, blocked;
  played.add(m_cyclePlayed);
  played.add(m_history);
  blocked.insert(m_track);
  blocked.add(m_queue);
  blocked.insert(m_dj.pending.value("to").toMap());
  int accepted = 0, held = -1;
  const bool comparing = m_dj.contender.comparing;
  bool reserve = full || comparing;
  for (int index : path.order) {
    if (index < 0 || index >= batch.size()) break;
    auto row = batch.at(index).toMap();
    const djidentity::Song song(row);
    const auto from = m_queue.isEmpty() ? m_track : m_queue.last().toMap();
    if (m_provider->unavailable(row) || (m_slop.skips() && m_slop.isFlagged(songId(row))) ||
        (offlineMode() && !local::isLocalTrack(row) && downloadedFileFor(row).isEmpty()) ||
        m_dj.rejected.contains(songId(from) + '\n' + songId(row)) ||
        (!row.value("djExplicitReplay").toBool() && played.contains(song)) || !blocked.insert(song)) break;
    // With two songs in hand, give a plain opening one more batch of
    // competition. Keep it available immediately if playback catches up.
    if (!reserve && before >= 2 && !m_dj.pool.isEmpty()) {
      reserve = std::any_of(pairs.cbegin(), pairs.cend(), [&](const QJsonValue &item) {
        const auto e = item.toArray();
        return e.size() == 12 && e.at(0).toInt() == 0 && e.at(1).toInt() == index + 1 &&
               !djbeat::provenRemix(e) && djbeat::viable(e, clocks, int(batch.size()));
      });
    }
    if (reserve) {
      auto &best = m_dj.contender;
      for (const auto &item : pairs) {
        const auto edge = item.toArray();
        if (edge.at(0).toInt(-1) != 0 || edge.at(1).toInt() != index + 1 ||
            !djbeat::viable(edge, clocks, int(batch.size()))) continue;
        const double score = djbeat::quality(edge);
        const bool remix = djbeat::provenRemix(edge);
        if (!best.song.isEmpty() && (remix != best.remix ? best.remix : score <= best.score)) continue;
        if (!best.song.isEmpty() && held < 0) m_dj.standby.append(best.song);
        best = {row, anchor, m_dj.scanSettings, score, remix, !full && !comparing};
        held = index;
      }
      break;
    }
    row.remove("djExplicitReplay");
    m_queue.append(row);
    m_orderedQueue.append(row);
    ++accepted;
  }
  if (full)
    qInfo() << "Playback: Auto Mix lookahead | improved" << (held >= 0) << "| ready" << !m_dj.contender.song.isEmpty();
  else
    qInfo() << "Playback: DJ Auto Mix applied | early beatmatches" << accepted << "| queued" << m_queue.size();
  const auto used = path.order.mid(0, accepted);
  for (int i = 0; i < batch.size(); ++i) {
    const auto clock = clocks.at(i + 1).toArray();
    if (m_bestMix.djMeasured(i + 1)) m_dj.checked.insert(songId(batch.at(i).toMap()));
    if (i != held && !used.contains(i) && clock.size() == 4 && clock.at(0).toDouble() > 0 &&
        clock.at(1).toDouble() > 0 && std::min(clock.at(2).toDouble(), clock.at(3).toDouble()) >= .61)
      m_dj.standby.append(batch.at(i));
  }
  while (m_dj.standby.size() > 48) m_dj.standby.removeFirst();
  if (full) {
    const bool ready = !m_dj.contender.song.isEmpty();
    m_dj.breadth = ready ? 0 : std::min(4, m_dj.breadth + 1);
    m_dj.status = ready ? tr("%1 up next · Next match ready").arg(before)
                        : tr("%1 up next · Searching again soon").arg(before);
    scheduleDjSearch(compareInterval);
  } else if (reserve && !m_dj.contender.song.isEmpty()) {
    if (comparing) m_dj.contender.comparing = false;
    m_dj.status = tr("%1 up next · Comparing more mixes").arg(before);
    scheduleDjSearch(0);
  } else if (accepted) {
    djQueueExtended(!before);
  } else {
    m_dj.breadth = std::min(4, m_dj.breadth + 1);
    const auto clock = clocks.at(0).toArray();
    if (m_queue.isEmpty() && m_dj.reserve.isEmpty()) {
      // Keep a separate, verified pair for a natural track boundary. It never enters Up Next as a match.
      double best = std::numeric_limits<double>::lowest();
      QSet<int> excluded;
      for (int i = 0; i < batch.size(); ++i) {
        const djidentity::Song song(batch.at(i).toMap());
        if (played.contains(song) || !blocked.insert(song)) excluded.insert(i + 1);
      }
      for (const auto &item : pairs) {
        const auto edge = item.toArray();
        const int from = edge.at(0).toInt(), to = edge.at(1).toInt();
        if (from < 1 || !djbeat::viable(edge, clocks, int(batch.size()))) continue;
        if (excluded.contains(from) || excluded.contains(to)) continue;
        const auto a = batch.at(from - 1).toMap(), b = batch.at(to - 1).toMap();
        if (m_dj.rejected.contains(songId(a) + '\n' + songId(b))) continue;
        const double fit = djbeat::quality(edge);
        if (fit > best) { m_dj.reserve = {a, b}; best = fit; }
      }
    }
    if (m_waitingForAutoplay && resumeDjRun()) return;
    // Give the current stream time to load. If the same anchor repeatedly fails to
    // decode, fetching more candidates cannot produce an edge from that song.
    const bool noClock = m_bestMix.djAnchorMeasured() && clock.size() == 4 &&
                         (clock.at(1).toDouble() <= 0 || clock.at(3).toDouble() < .61);
    if (m_bestMix.djAnchorMeasured() || !m_queue.isEmpty() || m_loading) m_dj.anchorFailures = 0;
    else ++m_dj.anchorFailures;
    const bool unavailable = m_dj.anchorFailures >= 3;
    if (m_queue.isEmpty() && !m_dj.reserve.isEmpty() && (noClock || unavailable)) {
      m_dj.waitingForEnd = true;
      m_dj.status = tr("Beatmatched pair ready · Starts after this song");
    } else {
      m_dj.status = m_queue.isEmpty() ? tr("No verified match yet · Checking more songs")
                                     : tr("%1 up next · Checking more songs").arg(m_queue.size());
      scheduleDjSearch(m_dj.pool.isEmpty() && !m_dj.request ? 500 : 100);
    }
  }
  emit djSessionChanged();
}

void PlaybackController::djQueueExtended(bool first) {
  m_dj.contender = {};
  m_dj.misses = m_dj.anchorFailures = m_dj.breadth = 0;
  m_dj.reserve.clear();
  m_dj.checked.clear();
  // Try other measured candidates against the new tail.
  m_dj.pool.append(std::exchange(m_dj.standby, {}));
  m_dj.status = tr("%1 verified up next · Looking for more").arg(m_queue.size());
  if (first) refreshQueueHead();
  emit queueChanged();
  emit stateChanged();
  updateSystemMedia();
  savePlaybackState();
  if (m_waitingForAutoplay && !m_loading && !m_queue.isEmpty()) {
    m_waitingForAutoplay = false;
    next();
  }
  scheduleDjSearch(250);
}

bool PlaybackController::resumeDjRun() {
  if (m_dj.reserve.size() != 2 || !m_queue.isEmpty() || m_loading || m_crossfadeActive) return false;
  auto run = std::exchange(m_dj.reserve, {});
  m_dj.waitingForEnd = false;
  djidentity::Songs occupied;
  occupied.add(m_cyclePlayed);
  occupied.add(m_history);
  occupied.insert(m_track);
  for (const auto &item : run) {
    const auto song = item.toMap();
    if (!occupied.insert(song)) return false;
    if (m_provider->unavailable(song) || (m_slop.skips() && m_slop.isFlagged(songId(song))) ||
        (offlineMode() && !local::isLocalTrack(song) && downloadedFileFor(song).isEmpty())) return false;
  }
  m_dj.mixAnchor.clear();
  m_dj.request = 0;
  m_dj.recycleContender();
  if (m_bestMix.busy()) {
    m_dj.pool = m_bestMix.snapshot() + m_dj.pool;
    m_bestMix.cancel();
  }
  m_dj.retry = m_dj.misses = m_dj.breadth = m_dj.anchorFailures = 0;
  m_dj.checked.clear();
  m_waitingForAutoplay = false;
  m_cyclePlayed.append(m_track);
  const auto opener = run.takeFirst().toMap();
  m_orderedQueue = m_queue = run;
  m_dj.status = tr("New beatmatched pair · Looking for more");
  qInfo() << "Playback: DJ Auto Mix resumed at track boundary";
  startTrack(opener);
  emit queueChanged();
  return true;
}

void PlaybackController::reviseDjTail(int keep, const QVariantMap &priority) {
  if (!djSessionActive() || m_dj.frozen) return;
  keep = std::clamp(keep, 0, int(m_queue.size()));
  m_dj.mixAnchor.clear();
  m_dj.retry = m_dj.request = 0;
  m_dj.recycleContender();
  m_dj.waitingForEnd = false;
  m_dj.reserve.clear();
  m_dj.breadth = m_dj.anchorFailures = 0;
  m_dj.checked.clear();
  if (m_bestMix.busy()) {
    m_dj.pool = m_bestMix.snapshot() + m_dj.pool;
    m_bestMix.cancel();
  }
  m_dj.pool = m_queue.mid(keep) + m_dj.pool;
  m_queue = m_queue.mid(0, keep);
  m_orderedQueue = m_queue;
  if (!priority.isEmpty()) {
    m_dj.pool.removeAll(priority);
    auto requested = priority;
    djidentity::Songs played;
    played.add(m_cyclePlayed);
    played.add(m_history);
    if (played.contains(djidentity::Song(priority))) requested.insert("djExplicitReplay", true);
    m_dj.pool.prepend(requested);
  }
  if (!keep) refreshQueueHead();
  emit queueChanged();
  emit stateChanged();
  updateSystemMedia();
  savePlaybackState();
  scheduleDjSearch(0);
}

void PlaybackController::verifyDjHead() {
  if (!djSessionActive() || m_dj.frozen || m_queue.isEmpty() || m_crossfadeActive ||
      m_adaptiveMix.preparing() || !m_adaptiveMix.hasPair()) return;
  const auto pair = songId(m_track) + '\n' + songId(m_queue.first().toMap());
  if (pair != m_adaptiveMix.pair() || m_adaptiveMix.earlyBeatmatch()) return;
  if (!m_adaptiveMix.ready() && !m_adaptiveMix.standardFallback()) return;
  // A failed render can be a temporary read error. Retry once with the verified
  // order intact. An actual measurement that disagrees still requires a new pair.
  if (m_adaptiveMix.standardFallback() && m_dj.retriedPair != pair) {
    m_dj.retriedPair = pair;
    qInfo() << "Playback: DJ beat check retrying live render";
    m_adaptiveMix.clear();
    QTimer::singleShot(250, this, &PlaybackController::maybeStartCrossfade);
    return;
  }
  m_dj.rejected.insert(pair);
  qInfo() << "Playback: DJ beat check rejected live pair";
  reviseDjTail(0);
}
