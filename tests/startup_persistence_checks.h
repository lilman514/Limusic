// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

void PlaybackRecoveryTest::startupPersistence() {
  QSettings settings;
  settings.setValue("playback/persistenceEnabled", true);
  QTemporaryDir media;
  const auto tracks = queueAudioFiles(media, 8);
  QCOMPARE(tracks.size(), 5);
  Session session;
  auto &p = session.playback;
  p.ensurePlaybackBackend();
  p.m_audioEngineOutput.setMasterVolume(0);
  p.m_queue = p.m_orderedQueue = tracks.mid(1);
  p.startTrack(tracks.front().toMap());
  QVERIFY(p.m_startupSave.isActive());
  QVERIFY(!settings.contains("playback/persistedQueue"));

  const auto firstTimer = p.m_startupSave.timerId();
  p.schedulePlaybackSave();
  QCOMPARE(p.m_startupSave.timerId(), firstTimer);
  p.m_queue = p.m_orderedQueue = tracks.mid(2);
  p.startTrack(tracks[1].toMap());
  QVERIFY(!settings.contains("playback/persistedTrack"));
  QTRY_VERIFY_WITH_TIMEOUT(settings.contains("playback/persistedTrack"), 4000);
  QCOMPARE(settings.value("playback/persistedTrack").toMap().value("id"), "local:1");
  QCOMPARE(settings.value("playback/persistedQueue").toList(), tracks.mid(2));
  QCOMPARE(settings.value("playback/persistedShuffleSource").toList(), tracks.mid(2));
  QVERIFY(!p.m_startupSave.isActive());

  p.m_queue = p.m_orderedQueue = tracks.mid(3);
  p.startTrack(tracks[2].toMap());
  QVERIFY(p.m_startupSave.isActive());
  p.stop();
  QVERIFY(!p.m_startupSave.isActive());
  QCOMPARE(settings.value("playback/persistedTrack").toMap().value("id"), "local:2");

  p.startTrack(tracks[3].toMap());
  QVERIFY(p.m_startupSave.isActive());
  p.setPlaybackPersistenceEnabled(false);
  QVERIFY(!p.m_startupSave.isActive());
  QVERIFY(!settings.contains("playback/persistedTrack"));
}
