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

#pragma once

void PlaybackRecoveryTest::djPlaylistKeepsPlannedOrder() {
  Session session;
  QVERIFY(session.auth.setSession("SAPISID=fixture; SID=fixture"));
  session.provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
  auto &player = session.playback;
  const auto song = [](QString id) { return QVariantMap{{"id", id}, {"type", "song"}, {"durationSeconds", 60}}; };
  const QVariantList tracks{song("first"), song("second"), song("third"), song("fourth")};
  const auto upcoming = tracks.mid(2);
  djPlaylist::remember("PLfixture");
  player.playCollection(tracks, 1, false, "PLnormal");
  player.bestMix()->orderReady(upcoming, {0, 1});
  QVERIFY(player.bestMixSorted());
  player.m_track.insert("autoplayGenerated", true);
  player.playCollection(tracks, 1, false, "VLPLfixture");
  QVERIFY(player.djPlaylist());
  QVERIFY(!player.bestMixSorted());
  player.toggleBestMix();
  QVERIFY(!player.bestMix()->busy());
  player.bestMix()->orderReady(upcoming, {1, 0});
  QCOMPARE(player.queue(), upcoming);
  player.playCollection(tracks, 1, false, "VLPLnormal");
  QVERIFY(!player.djPlaylist());
  player.toggleBestMix();
  QVERIFY(player.bestMix()->busy());
  player.m_track.insert("autoplayGenerated", true);
  player.playCollection(tracks, 1, false, "PLfixture");
  QVERIFY(!player.bestMix()->busy());
  QCOMPARE(player.queue(), upcoming);
  player.clearQueue();
  QVERIFY(!player.djPlaylist());
}

void PlaybackRecoveryTest::reorderingInvalidatesStalePreload() {
  Session session;
  QVERIFY(session.auth.setSession("SAPISID=fixture; SID=fixture"));
  session.provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
  load(session);
  auto &p = session.playback;
  const auto song = [](QString id) { return QVariantMap{{"type", "song"}, {"id", id}, {"durationSeconds", 60}}; };
  p.m_queue = {song("A"), song("B"), song("C")};
  p.m_orderedQueue = p.m_queue;
  p.setCrossfadeEnabled(true);
  const auto old = p.m_nextRequest;
  QVERIFY(old);
  p.moveQueueItem(1, 2);
  QCOMPARE(p.m_nextRequest, old);
  p.moveQueueItem(1, 0);
  QCOMPARE(p.m_preparedTrack, song("C"));
  const auto replacement = p.m_nextRequest;
  QVERIFY(replacement && replacement != old);
  session.provider.resultReady(old, stream());
  QVERIFY(p.m_nextPlayer->source().isEmpty());
  QCOMPARE(p.m_nextRequest, replacement);
  p.enqueue(song("D"), true);
  QCOMPARE(p.m_preparedTrack, song("D"));
  QVERIFY(p.m_nextRequest && p.m_nextRequest != replacement);
  session.provider.resultReady(replacement, stream());
  QVERIFY(p.m_nextPlayer->source().isEmpty());
  p.removeFromQueue(0);
  QCOMPARE(p.m_preparedTrack, song("C"));
  const auto failed = p.m_nextRequest;
  QVERIFY(failed);
  session.provider.requestFailed(failed, "timeout");
  QVERIFY(p.m_nextRequest && p.m_nextRequest != failed);
  session.provider.requestFailed(p.m_nextRequest, "timeout");
  p.prepareNextTrack();
  QVERIFY(!p.m_nextRequest);
  QVERIFY(p.mixLabel().isEmpty());
  p.clearQueue();
  QVERIFY(p.m_preparedTrack.isEmpty());
  QVERIFY(!p.m_nextRequest);

  const QVariantList tracks{song("A"), song("B"), song("C")};
  p.playCollection(tracks, 0);
  p.bestMix()->orderReady(tracks.mid(1), {1, 0});
  QVERIFY(p.bestMixSorted());
  auto first = song("A");
  first.insert("queueOrigin", QVariantMap{{"kind", "artistTopSongs"}});
  p.playCollection({first, song("B"), song("C")}, 0);
  QVERIFY(!p.bestMixSorted() && !p.bestMix()->busy());
  QCOMPARE(p.queue(), tracks.mid(1));
}

namespace {
QVariantList queueAudioFiles(QTemporaryDir &media, int seconds) {
  QVariantList tracks;
  const auto wave = silentWave(seconds);
  for (int i = 0; i < 5; ++i) {
    QFile file(media.filePath(QString("%1.wav").arg(i)));
    if (!file.open(QIODevice::WriteOnly) || file.write(wave) != wave.size()) return {};
    tracks.append(QVariantMap{{"id", QString("local:%1").arg(i)}, {"type", "song"},
                              {"localPath", file.fileName()}, {"durationSeconds", seconds}});
  }
  return tracks;
}
}

void PlaybackRecoveryTest::playNextMixesTheNewHead() {
  QTemporaryDir media;
  const auto tracks = queueAudioFiles(media, 5);
  QCOMPARE(tracks.size(), 5);
  Session session;
  auto &p = session.playback;
  p.setCrossfadeEnabled(true);
  p.setCrossfadeDuration(2);
  p.m_queue = tracks.mid(1, 2);
  p.m_orderedQueue = p.m_queue;
  p.startTrack(tracks.first().toMap());
  QTRY_COMPARE(p.m_preparedTrack, tracks[1].toMap());
  p.moveQueueItem(1, 0);
  QCOMPARE(p.m_preparedTrack, tracks[2].toMap());
  p.enqueue(tracks[3].toMap(), true);
  QCOMPARE(p.m_preparedTrack, tracks[3].toMap());
  QTRY_VERIFY_WITH_TIMEOUT(p.crossfadeActive(), 6500);
  QCOMPARE(p.transitionTrack().value("id"), "local:3");
  p.moveQueueItem(0, 1);
  p.moveQueueItem(1, 0);
  p.removeFromQueue(0);
  QCOMPARE(p.queue().first(), tracks[3]);
  p.enqueue(tracks[4].toMap(), true);
  QCOMPARE(p.queue().at(1), tracks[4]);
  p.moveQueueItem(2, 3);
  QTRY_COMPARE_WITH_TIMEOUT(p.track().value("id"), "local:3", 5000);
  QCOMPARE(p.queue(), QVariantList({tracks[4], tracks[1], tracks[2]}));
}

void PlaybackRecoveryTest::adaptiveMixFollowsPlayNext() {
  QTemporaryDir media;
  Session session;
  auto &p = session.playback;
  if (!p.m_adaptiveMix.available()) QSKIP("Adaptive mix worker not installed");
  const auto tracks = queueAudioFiles(media, 180);
  QCOMPARE(tracks.size(), 5);
  p.m_adaptiveMix.setMode("adaptive");
  p.setCrossfadeEnabled(true);
  p.m_queue = tracks.mid(1, 2);
  p.m_orderedQueue = p.m_queue;
  p.startTrack(tracks.first().toMap());
  QTRY_COMPARE(p.m_adaptiveMix.pair(), "local:0\nlocal:1");
  p.enqueue(tracks[3].toMap(), true);
  QVERIFY(p.m_adaptiveMix.pair() != "local:0\nlocal:1");
  QTRY_COMPARE(p.m_adaptiveMix.pair(), "local:0\nlocal:3");
  p.moveQueueItem(1, 2);
  QCOMPARE(p.m_adaptiveMix.pair(), "local:0\nlocal:3");
  p.moveQueueItem(1, 0);
  QTRY_COMPARE(p.m_adaptiveMix.pair(), "local:0\nlocal:2");
}

void PlaybackRecoveryTest::adaptiveFallbackAfterBestMix() {
  QTemporaryDir media;
  Session session;
  auto &p = session.playback;
  if (!p.m_adaptiveMix.available()) QSKIP("Adaptive mix worker not installed");
  const auto tracks = queueAudioFiles(media, 60);
  QCOMPARE(tracks.size(), 5);
  p.m_adaptiveMix.setMode("adaptive");
  p.setCrossfadeEnabled(true);
  p.setCrossfadeDuration(6);
  p.m_queue = tracks.mid(1, 2);
  p.m_orderedQueue = p.m_queue;
  p.startTrack(tracks.first().toMap());
  QTRY_COMPARE(p.m_adaptiveMix.pair(), "local:0\nlocal:1");
  p.bestMix()->orderReady(tracks.mid(1, 2), {1, 0});
  QVERIFY(p.bestMixSorted());
  QTRY_COMPARE(p.m_adaptiveMix.pair(), "local:0\nlocal:2");
  p.toggleBestMix();
  QVERIFY(!p.bestMixSorted());
  QTRY_COMPARE(p.m_adaptiveMix.pair(), "local:0\nlocal:1");
  p.pause();
  p.bestMix()->orderReady(tracks.mid(1, 2), {1, 0});
  QCOMPARE(p.mixLabel(), "Mix ~0:57");
  p.m_adaptiveMix.failPair("local:0\nlocal:2",
      "Shared planner keeps the natural boundary (tempo-distance: fixture)");
  QCOMPARE(p.mixStart(), 57.0);
  QCOMPARE(p.mixLabel(), "Fade at 0:57");
  p.seek(56.4);
  p.toggle();
  QTRY_VERIFY_WITH_TIMEOUT(p.crossfadeActive(), 3500);
  QCOMPARE(p.mixLabel(), "Mixing");
  QCOMPARE(p.transitionTrack().value("id"), "local:2");
  QTRY_COMPARE_WITH_TIMEOUT(p.track().value("id"), "local:2", 6000);
}

void PlaybackRecoveryTest::migratesMixerPreference() {
  QSettings settings;
  settings.setValue("playback/crossfadeMode", "adaptive");
  settings.setValue("playback/previewMix", false);
  settings.setValue("playback/previewMixStyle", "balanced");
  settings.setValue("playback/djMixes", false);
  Session session;
  auto &player = session.playback;
  auto &mix = player.m_adaptiveMix;
  QVERIFY(mix.available());
  QVERIFY(mix.enabled());
  QVERIFY(!player.djMixes());
  mix.setAvailable(false);
  QVERIFY(!mix.enabled());
  mix.setAvailable(true);
  QVERIFY(mix.enabled());
  player.setDjMixes(true);
  QVERIFY(player.djMixes());
  QCOMPARE(mix.mixStyleChoice(), "dj");
  player.setDjMixes(false);
  QCOMPARE(mix.mixStyleChoice(), "balanced");
  QVERIFY(mix.enabled());
}

void PlaybackRecoveryTest::unavailableTracks() {
  Session session;
  QVERIFY(session.auth.setSession("SAPISID=fixture; SID=fixture"));
  session.provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
  auto &p = session.playback;
  YouTubeCatalog catalog(&session.provider);
  PlaylistController playlist(&catalog, &session.auth);
  const QVariantMap item{{"browseId", "VLPLtestavailability"}};
  const QVariantMap blocked{{"type", "song"}, {"id", "unavailable"}};
  const QVariantMap good{{"type", "song"}, {"id", "playable123"}, {"thumbnail", "fixture"}};
  const QVariantMap removed{{"type", "song"}, {"id", "removed1234"}, {"unplayable", true}};
  const QVariantList tracks{removed, blocked, good, blocked};
  playlist.openPlaylist(item);
  session.provider.resultReady(invocations.size(), QJsonObject{{"tracks", QJsonArray::fromVariantList(tracks)}});
  QCOMPARE(playlist.detail().value("tracks").toList().size(), 3);
  p.playCollection(tracks, 0, false, "PLtestavailability");
  QCOMPARE(p.m_track, blocked);
  const auto failed = p.m_request;
  p.setRepeatMode("one");
  session.provider.requestFailed(failed, "[YT_UNAVAILABLE] Video unavailable in this region");
  QCOMPARE(p.m_track, good);
  QVERIFY(p.m_request && p.m_request != failed);
  QVERIFY(p.m_queue.isEmpty() && p.m_orderedQueue.isEmpty() && p.m_history.isEmpty());
  QCOMPARE(playlist.detail().value("tracks").toList(), QVariantList{good});
  playlist.openPlaylist(item);
  QCOMPARE(playlist.detail().value("tracks").toList(), QVariantList{good});
  p.enqueue(blocked, true);
  p.appendPlaylistTracks("PLtestavailability", {blocked, removed});
  p.applyAutoplay(QJsonArray::fromVariantList({blocked, removed}));
  QVERIFY(p.m_queue.isEmpty());
  session.provider.requestFailed(failed, "[YT_UNAVAILABLE] Video unavailable");
  QCOMPARE(p.m_track, good);
  session.provider.requestFailed(p.m_request, "Connection timed out");
  QCOMPARE(p.m_track, good);
  QVERIFY(!session.provider.unavailable(good));
  QVERIFY(!p.loading());
}

void PlaybackRecoveryTest::unavailablePreload() {
  Session session;
  QVERIFY(session.auth.setSession("SAPISID=fixture; SID=fixture"));
  session.provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
  load(session);
  auto &p = session.playback;
  const auto current = p.m_track;
  const auto blocked = p.m_queue.first().toMap();
  const QVariantMap good{{"type", "song"}, {"id", "playable123"}};
  p.m_queue = {blocked, good, blocked};
  p.m_orderedQueue = p.m_queue;
  p.setCrossfadeEnabled(true);
  const auto failed = p.m_nextRequest;
  QVERIFY(failed);
  session.provider.requestFailed(failed, "[YT_UNAVAILABLE] Video unavailable");
  QCOMPARE(p.m_track, current);
  QCOMPARE(p.position(), 42.0);
  QCOMPARE(p.m_queue, QVariantList{good});
  QCOMPARE(p.m_orderedQueue, p.m_queue);
  QCOMPARE(p.m_preparedTrack, good);
  QVERIFY(p.m_nextRequest && p.m_nextRequest != failed);
  session.provider.resultReady(failed, stream());
  QCOMPARE(p.m_preparedTrack, good);
  QVERIFY(p.m_nextPlayer->source().isEmpty());
}

void PlaybackRecoveryTest::unavailableLastRow() {
  Session session;
  QVERIFY(session.auth.setSession("SAPISID=fixture; SID=fixture"));
  session.provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
  auto &p = session.playback;
  const QVariantMap blocked{{"id", "blocked1234"}, {"type", "song"}};
  const QVariantMap last{{"id", "another1234"}, {"type", "song"}};
  p.playCollection({blocked}, 0, false, "PLfixture", "later");
  const auto page = p.m_queueRequest;
  QVERIFY(page);
  session.provider.requestFailed(p.m_request, "[YT_UNAVAILABLE] Video unavailable");
  QVERIFY(!p.loading() && p.m_track.isEmpty());
  session.provider.resultReady(page, QJsonObject{{"tracks", QJsonArray::fromVariantList({blocked, last})}});
  QCOMPARE(p.m_track, last);
  p.setRepeatMode("all");
  session.provider.requestFailed(p.m_request, "[YT_UNAVAILABLE] Video unavailable");
  QVERIFY(!p.loading() && p.m_track.isEmpty() && !p.m_request && p.m_queue.isEmpty());
}
