// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

void PlaybackRecoveryTest::selectedTrackStarts_data() {
  QTest::addColumn<bool>("audioFirst");
  QTest::addColumn<bool>("paused");
  QTest::newRow("song then video") << true << false;
  QTest::newRow("video before song") << false << false;
  QTest::newRow("pause while loading") << false << true;
  QTest::newRow("pause before video") << true << true;
}

void PlaybackRecoveryTest::selectedTrackStarts() {
  QFETCH(bool, audioFirst);
  QFETCH(bool, paused);
  Session session;
  QVERIFY(session.auth.setSession("SAPISID=fixture; SID=fixture"));
  session.provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
  auto &playback = session.playback;
  playback.m_proxy->setRangeReader([wave = silentWave()](const QJsonObject &, qint64 start,
                                                        qint64 end, auto done) {
    QTimer::singleShot(0, [wave, start, end, done] { done(wave.mid(start, end - start + 1), 0); });
  });
  playback.playSong({{"id", "abcdefghijk"}, {"type", audioFirst ? "song" : "video"}});
  const auto request = playback.m_request;
  QVERIFY(request);
  if (audioFirst) {
    session.provider.resultReady(request, stream());
    QTRY_VERIFY(playback.position() > 0);
    playback.seek(23);
    QTRY_VERIFY(playback.position() >= 23);
  }
  if (paused)
    playback.pause();
  playback.playVideoSource(stream());
  if (!audioFirst)
    session.provider.resultReady(request, stream());
  QTRY_VERIFY(playback.m_player->isSeekable());
  QTRY_COMPARE(playback.playing(), !paused);
  if (audioFirst)
    QTRY_VERIFY(playback.m_player->position() >= 23000);
  if (!paused)
    QTRY_VERIFY(playback.position() > 0);
}
