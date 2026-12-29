// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <QElapsedTimer>

static void loadDjRecordings(const QString &path, QVariantList &set, int limit) {
  const auto files = QDir(path).entryInfoList({"*.audio", "*.m4a", "*.mp3", "*.wav", "*.flac", "*.opus", "*.ogg"},
                                              QDir::Files | QDir::NoSymLinks, QDir::Name);
  for (int i = 0; i < files.size() && set.size() < limit; ++i) {
    const auto file = files[i].absoluteFilePath();
    QProcess probe;
    probe.start(QCoreApplication::applicationDirPath() + "/ffprobe",
                {"-v", "error", "-protocol_whitelist", "file", "-show_entries", "format=duration",
                 "-of", "default=nw=1:nk=1", file});
    QVERIFY(probe.waitForFinished(10000));
    const double duration = probe.readAllStandardOutput().trimmed().toDouble();
    if (duration < 45 || duration > 900) continue;
    auto row = djSong(local::trackIdForPath(file));
    row.insert("localPath", file);
    row.insert("index", i);
    row.insert("durationSeconds", duration);
    set.append(row);
  }
}

void PlaybackRecoveryTest::playlistDjLoopPlayback() {
  const auto path = qEnvironmentVariable("LIMUSIC_LOOP_CHECK_FOLDER");
  if (path.isEmpty()) QSKIP("Optional local loop remix playback check");
  QVariantList tracks;
  loadDjRecordings(path, tracks, 2);
  QCOMPARE(tracks.size(), 2);
  Session session;
  QVERIFY(session.auth.setSession("SAPISID=fixture; SID=fixture"));
  session.provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
  auto &p = session.playback;
  auto &mix = p.m_adaptiveMix;
  QVERIFY(p.djMixesAvailable());
  p.ensurePlaybackBackend();
  p.m_audioEngineOutput.setMasterVolume(0);
  p.setDjMixes(true);
  QSignalSpy discovery(&p, &PlaybackController::needDjCandidates);
  QSignalSpy progress(&p.m_audioEngineOutput, &AudioEngineOutput::crossfadeProgressChanged);
  QSignalSpy finished(&p.m_audioEngineOutput, &AudioEngineOutput::crossfadeFinished);
  QElapsedTimer clock;
  clock.start();
  p.playCollection(tracks);
  const auto first = tracks.front().toMap().value("id"), next = tracks.back().toMap().value("id");
  QCOMPARE(p.track().value("id"), first);
  QVERIFY(p.djMixes() && !p.djSessionActive() && !p.bestMixSorted());
  const int minimum = std::max(16, qEnvironmentVariableIntValue("LIMUSIC_LOOP_CHECK_BEATS"));
  while (clock.elapsed() < 125000 && !p.crossfadeActive() && p.track().value("id") == first &&
         p.errorMessage().isEmpty() && mix.mixDiagram().value("loopBeats").toInt() < minimum)
    QTest::qWait(40);
  const auto diagram = mix.mixDiagram();
  const int beats = diagram.value("loopBeats").toInt();
  const double start = p.mixStart(), length = mix.duration(), resume = mix.incomingCue() + length;
  qInfo() << "Playlist loop selection after" << clock.elapsed() << "ms | pass" << mix.refinementPass()
          << mix.mixStyle() << "| beats" << beats << "| from" << diagram.value("interludeFrom").toDouble()
          << "| to" << diagram.value("interludeTo").toDouble() << "| shift" << diagram.value("vocalShift").toInt()
          << "| start" << start << "| remaining" << p.duration()-start << "| render" << length
          << "| together" << mix.measuredOverlap() << "| cue" << mix.incomingCue() << "| resume" << resume;
  QVERIFY2(p.errorMessage().isEmpty(), qPrintable(p.errorMessage()));
  QVERIFY2(beats >= minimum && mix.ready() && p.renderedMix() && !p.crossfadeActive(), qPrintable(mix.status()));
  QCOMPARE(diagram.value("method"), "stem_exchange");
  QCOMPARE(p.queue().size(), 1);
  QCOMPARE(p.queue().front().toMap().value("id"), next);
  QVERIFY(start > 4. && p.m_player->isSeekable());
  // Same sequence as the queue's Jump to mix button.
  mix.lockPlan();
  p.seek(start - 4.);
  QTRY_VERIFY_WITH_TIMEOUT(p.crossfadeActive(), 9000);
  QVERIFY(p.m_audioEngineOutput.adaptiveMixActive());
  QCOMPARE(mix.mixDiagram(), diagram);
  clock.restart();
  QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty(), 36000);
  const double elapsed = clock.elapsed() / 1000., position = p.position();
  qInfo() << "Playlist loop handoff after" << elapsed << "s | progress updates" << progress.size()
          << "| next position" << position << "| resume error" << position-resume << "s";
  QCOMPARE(finished.size(), 1);
  QVERIFY(!progress.isEmpty() && progress.last().front().toDouble() >= .999);
  QVERIFY(qAbs(elapsed - length) < 1.25 && qAbs(position - resume) < .65);
  QCOMPARE(p.track().value("id"), next);
  QCOMPARE(p.djSessionTransition().value("loopBeats").toInt(), beats);
  QVERIFY(!p.crossfadeActive() && p.playing() && p.queue().isEmpty() && discovery.isEmpty());
  QTRY_VERIFY_WITH_TIMEOUT(p.position() > position + .5, 3000);
  QVERIFY(p.errorMessage().isEmpty() && p.track().value("id") == next);
}

void PlaybackRecoveryTest::playlistDjLibraryCheck() {
  const auto path = qEnvironmentVariable("LIMUSIC_PLAYLIST_CHECK_FOLDER");
  if (path.isEmpty()) QSKIP("Optional playlist recording comparison");
  Session session;
  auto &p = session.playback;
  QVariantList set;
  loadDjRecordings(path, set, 16);
  QVERIFY(set.size() >= 4);
  p.m_loading = true;
  p.m_track = set.takeFirst().toMap();
  p.m_queue = p.m_orderedQueue = set;
  QSignalSpy discovery(&p, &PlaybackController::needDjCandidates);
  p.toggleBestMix();
  QTRY_VERIFY_WITH_TIMEOUT(!p.bestMix()->busy(), 150000);
  QVERIFY2(p.bestMixSorted(), qPrintable(p.bestMix()->error()));
  QVERIFY(p.djMixes() && !p.djSessionActive());
  auto remaining = set;
  for (const auto &song : p.queue()) QVERIFY(remaining.removeOne(song));
  QVERIFY(remaining.isEmpty());
  const auto ordered = p.queue();
  p.toggleBestMix();
  QCOMPARE(p.queue(), set);
  QVERIFY(!p.bestMixSorted() && p.djMixes());
  auto &mix = p.m_adaptiveMix;
  auto from = p.track();
  for (int i = 0; i < 3; ++i) {
    const auto to = ordered.at(i).toMap();
    mix.prepare(QString("pair%1").arg(i), QUrl::fromLocalFile(from.value("localPath").toString()),
                QUrl::fromLocalFile(to.value("localPath").toString()), from.value("durationSeconds").toDouble(),
                0, from, to, 6, false);
    QTRY_VERIFY_WITH_TIMEOUT(!mix.preparing(), 45000);
    QVERIFY2(mix.ready(), qPrintable(mix.status()));
    qInfo() << "Ordinary playlist pair" << i << mix.mixStyle() << mix.mixBpm() << mix.mixDiagram();
    from = to;
  }
  QVERIFY(discovery.isEmpty() && invocations.isEmpty());
  QCOMPARE(p.queue(), set);
}
