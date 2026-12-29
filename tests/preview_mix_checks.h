// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <cmath>
#include <QtEndian>
#include "playback/adaptive_mix/adaptive_mix_diagram.h"

void PlaybackRecoveryTest::previewMixSelection() {
  QJsonArray bins;
  for (int i = 0; i < 72; ++i) bins.append(50);
  const QJsonObject diagram{{"method", "live_remix"}, {"outgoing", bins}, {"incoming", bins}, {"shared", bins},
                            {"exchange", 8}, {"overlap", 9}, {"longest", 6}, {"leadSwap", 8}, {"vocalIn", 9},
                            {"drumsAt", 4}, {"musicAt", 10}, {"remixFrom", 4}, {"remixTo", 7}};
  QJsonObject header{{"mixMethod", "live_remix"}, {"mixDiagram", diagram}};
  QVERIFY(!readMixDiagram(header, 16, 100).isEmpty());
  header["hybrid"] = true;
  header["remixOutgoing"] = false;
  header["vocalShift"] = -2;
  const auto normalized = readMixDiagram(header, 16, 100);
  QVERIFY(normalized.value("hybrid").toBool());
  QCOMPARE(normalized.value("vocalShift").toInt(), -2);
  QCOMPARE(normalized.value("remixOutgoing"), false);
  header["vocalShift"] = .5;
  QVERIFY(readMixDiagram(header, 16, 100).isEmpty());

  auto exchange = diagram;
  exchange["method"] = "stem_exchange";
  {
    const auto parse = [&](QJsonValue roll, const QString &method = QStringLiteral("stem_exchange")) {
      auto source = exchange;
      source["method"] = method;
      source["stemRoll"] = roll;
      return readMixDiagram({{"mixMethod", method}, {"mixDiagram", source}}, 16, 100);
    };
    auto levels = bins;
    levels[0] = 0;
    levels[71] = 100;
    const QJsonObject lane{{"outLevel", levels}, {"inLevel", bins}, {"outGain", bins}, {"inGain", levels}};
    const QJsonObject complete{{"drums", lane}, {"bass", lane}, {"music", lane}, {"voice", lane}};
    QCOMPARE(parse(complete).value("stemRoll").toMap(), complete.toVariantMap());
    QCOMPARE(parse(complete, "live_remix").value("stemRoll").toMap(), complete.toVariantMap());
    const auto plain = readMixDiagram({{"mixMethod", "stem_exchange"}, {"mixDiagram", exchange}}, 16, 100);
    QVERIFY(!plain.isEmpty() && !plain.contains("stemRoll"));
    QCOMPARE(parse(42), plain);
    QCOMPARE(parse(QJsonObject{{"bass", QJsonObject{{"outLevel", levels}}}}), plain);
    const auto bridge = parse(complete, "drum_bridge");
    QVERIFY(!bridge.isEmpty() && !bridge.contains("stemRoll"));
    auto extra = lane;
    extra["unknown"] = 42;
    const QJsonObject expected{{"drums", lane}};
    for (const QJsonValue bad : QJsonArray{-1, 101, 0.5, "50", true, QJsonValue()}) {
      auto samples = bins;
      samples[71] = bad;
      auto invalid = lane;
      invalid["inGain"] = samples;
      QJsonObject mixed{{"drums", extra}, {"voice", invalid}, {"unsupported", lane}};
      QCOMPARE(parse(mixed).value("stemRoll").toMap(), expected.toVariantMap());
    }
    auto shortRow = lane;
    levels.removeLast();
    shortRow["inLevel"] = levels;
    QCOMPARE(parse(QJsonObject{{"music", shortRow}}), plain);
  }
  QJsonObject layered{{"mixMethod", "stem_exchange"}, {"mixDiagram", exchange},
                      {"interludeFrom", 0.}, {"interludeTo", 16.}};
  QVERIFY(readMixDiagram(layered, 16, 100).isEmpty());
  for (const auto beats : {8, 12, 16}) {
    layered["interludeBeats"] = beats;
    QCOMPARE(readMixDiagram(layered, 16, 100).value("interludeBeats").toInt(), beats);
  }
  for (const auto beats : {0., 4., 8.5, 20.}) {
    layered["interludeBeats"] = beats;
    QVERIFY(readMixDiagram(layered, 16, 100).isEmpty());
  }
  layered["interludeBeats"] = 12;
  for (const auto start : {-1., 16., 17.}) {
    layered["interludeFrom"] = start;
    QVERIFY(readMixDiagram(layered, 16, 100).isEmpty());
  }
  layered["interludeFrom"] = 2.;
  layered["interludeTo"] = 16.01;
  QVERIFY(readMixDiagram(layered, 16, 100).isEmpty());
  auto section = exchange;
  section["interludeFrom"] = 2.;
  section["interludeTo"] = 7.;
  section["interludeBeats"] = 12;
  layered["mixDiagram"] = section;
  QVERIFY(readMixDiagram(layered, 16, 100).isEmpty());
  layered["interludeTo"] = 7.;
  QCOMPARE(readMixDiagram(layered, 16, 100).value("interludeTo").toDouble(), 7.);
  layered = QJsonObject{{"mixMethod", "stem_exchange"}, {"mixDiagram", section}};
  QCOMPARE(readMixDiagram(layered, 16, 100).value("interludeFrom").toDouble(), 2.);
  QJsonObject loop{{"mixMethod", "stem_exchange"}, {"mixDiagram", exchange}, {"loopBeats", 16}};
  QVERIFY(readMixDiagram(loop, 28, 100).isEmpty());
  loop["interludeFrom"] = 2.;
  loop["interludeTo"] = 27.;
  for (const auto beats : {8, 16, 32, 64}) {
    loop["loopBeats"] = beats;
    loop["interludeBeats"] = beats;
    QCOMPARE(readMixDiagram(loop, 28, 100).value("loopBeats").toInt(), beats);
  }
  for (const auto beats : {4, 13, 68}) {
    loop["loopBeats"] = beats;
    loop["interludeBeats"] = beats;
    QVERIFY(readMixDiagram(loop, 28, 100).isEmpty());
  }
  loop["loopBeats"] = 32;
  loop["interludeBeats"] = 16;
  QVERIFY(readMixDiagram(loop, 28, 100).isEmpty());
  loop["interludeBeats"] = 32;
  for (const auto shift : {-3., -1.5, 0., 3.}) {
    loop["vocalShift"] = shift;
    QVERIFY(readMixDiagram(loop, 28, 100).isEmpty());
  }
  for (const auto shift : {-2, -1, 1, 2}) {
    loop["vocalShift"] = shift;
    QCOMPARE(readMixDiagram(loop, 28, 100).value("vocalShift").toInt(), shift);
  }
  section["interludeBeats"] = 16;
  section["loopBeats"] = 16;
  section["vocalShift"] = -1;
  layered["mixDiagram"] = section;
  QCOMPARE(readMixDiagram(layered, 16, 100).value("vocalShift").toInt(), -1);
  layered["vocalShift"] = 1;
  QVERIFY(readMixDiagram(layered, 16, 100).isEmpty());
  QJsonObject trade{{"mixMethod", "stem_exchange"}, {"mixDiagram", exchange}};
  QVERIFY(!readMixDiagram(trade, 16, 100).isEmpty());
  trade["tradePart"] = "music";
  trade["tradeFrom"] = 2.;
  QVERIFY(readMixDiagram(trade, 16, 100).isEmpty());
  trade["tradeTo"] = 5.;
  QCOMPARE(readMixDiagram(trade, 16, 100).value("tradePart"), "music");
  trade["tradePart"] = "drums";
  QVERIFY(readMixDiagram(trade, 16, 100).isEmpty());
  for (const double end : {2., 4., 10.}) {
    trade["tradeTo"] = end;
    QVERIFY(readMixDiagram(trade, 16, 100).isEmpty());
  }
  trade["tradeTo"] = 3.;
  trade["tradeFrom"] = 0.;
  QVERIFY(readMixDiagram(trade, 16, 100).isEmpty());
  exchange["tradePart"] = "drums";
  exchange["tradeFrom"] = 1.;
  exchange["tradeTo"] = 3.;
  trade["mixDiagram"] = exchange;
  QVERIFY(readMixDiagram(trade, 16, 100).isEmpty());
  trade["tradeFrom"] = 1.;
  QCOMPARE(readMixDiagram(trade, 16, 100).value("tradeTo").toDouble(), 3.);
  trade = QJsonObject{{"mixMethod", "stem_exchange"}, {"mixDiagram", exchange}};
  QCOMPARE(readMixDiagram(trade, 16, 100).value("tradeFrom").toDouble(), 1.);
  exchange["tradePart"] = "vocals";
  trade["mixDiagram"] = exchange;
  QVERIFY(readMixDiagram(trade, 16, 100).isEmpty());

  QSettings().setValue("playback/previewMix", false);
  AdaptiveMixController mix;
  QVERIFY(mix.metaObject()->indexOfProperty("experimental") < 0);
  QCOMPARE(mix.available(), AdaptiveMixWorker::installed());
  QCOMPARE(mix.mixStyleChoice(), "balanced");
  QCOMPARE(mix.intensity(), 50);
  mix.setMixStyleChoice("dj");
  mix.setMixStyleChoice("invalid");
  mix.setIntensity(200);
  QCOMPARE(mix.intensity(), 100);
  mix.setIntensity(68);
  AdaptiveMixController restored;
  QCOMPARE(restored.mixStyleChoice(), "dj");
  QCOMPARE(restored.intensity(), 68);
  QCOMPARE(restored.available(), mix.available());
}

static void writeTestPulses(const QVariantList &tracks) {
  // A decaying test pulse every half-second, played through a muted output.
  auto wave = silentWave(60);
  for (int i = 0; i < 60 * 8000; ++i) {
    const double t = (i % 4000) / 8000.;
    qToLittleEndian<qint16>(qRound(3500 * std::sin(484 * t) * std::exp(-24 * t)), wave.data() + 44 + i * 2);
  }
  for (const auto &track : tracks) {
    QFile file(track.toMap().value("localPath").toString());
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(wave), wave.size());
  }
}

void PlaybackRecoveryTest::djSessionAdaptivePlayback() {
  QTemporaryDir media;
  Session session;
  auto &player = session.playback;
  auto &mix = player.m_adaptiveMix;
  if (!mix.available()) QSKIP("Preview mixer unavailable");
  const auto tracks = queueAudioFiles(media, 60).mid(0, 2);
  QCOMPARE(tracks.size(), 2);
  writeTestPulses(tracks);
  player.ensurePlaybackBackend();
  player.m_audioEngineOutput.setMasterVolume(0);
  QVERIFY(!player.crossfadeEnabled());
  QVERIFY(player.startDjSession(tracks, false, true));
  QTRY_VERIFY_WITH_TIMEOUT(!mix.preparing() && mix.previewPair(), 12000);
  QVERIFY2(mix.ready(), qPrintable(mix.status()));
  QCOMPARE(mix.mixStyleChoice(), "dj");
  QVERIFY(!mix.djExit().isEmpty() && !mix.djEntry().isEmpty());
  const auto duration = player.mixDuration();
  QVERIFY(duration > 3);
  player.seek(player.mixStart() - 1.2);
  QTRY_VERIFY_WITH_TIMEOUT(player.crossfadeActive(), 5000);
  QVERIFY(player.m_audioEngineOutput.adaptiveMixActive());
  QTRY_COMPARE_WITH_TIMEOUT(player.track().value("id"), "local:1", 24000);
  QCOMPARE(player.djSessionTracks(), tracks);
  QCOMPARE(player.djSessionTransition().value("to").toMap().value("id"), "local:1");
  QVERIFY(player.m_dj.edges.contains("exit/local:0"));
  QVERIFY(player.m_dj.edges.contains("entry/local:1"));
  player.stopDjSession();
  QVERIFY(!player.crossfadeEnabled());
}

void PlaybackRecoveryTest::previewMixPlayback() {
  QTemporaryDir media;
  Session session;
  auto &player = session.playback;
  auto &mix = player.m_adaptiveMix;
  if (!mix.available()) QSKIP("Preview mixer unavailable");
  QVERIFY(mix.available());
  auto tracks = queueAudioFiles(media, 60);
  QCOMPARE(tracks.size(), 5);
  writeTestPulses(tracks);
  player.ensurePlaybackBackend();
  player.m_audioEngineOutput.setMasterVolume(0);
  mix.setMode("adaptive");
  player.setCrossfadeEnabled(true);
  player.m_queue = tracks.mid(1, 2);
  player.m_orderedQueue = player.m_queue;
  player.startTrack(tracks.first().toMap());
  QTRY_COMPARE(mix.pair(), "local:0\nlocal:1");
  QVERIFY(mix.previewPair());
  const auto source = player.m_nextPlayer->source();
  QTRY_VERIFY_WITH_TIMEOUT(!mix.preparing() && mix.previewPair(), 12000);
  QVERIFY2(mix.ready(), qPrintable(mix.status()));
  QCOMPARE(player.m_nextPlayer->source(), source);
  QCOMPARE(mix.waveform().size(), 72);
  const auto normal = player.mixDuration();
  QVERIFY(normal > 3);
  mix.setMixStyleChoice("natural");
  QTRY_VERIFY_WITH_TIMEOUT(mix.ready(), 8000);
  QVERIFY(player.mixDuration() < normal);
  mix.setPairChoice("full");
  QVERIFY(player.mixLabel().isEmpty());
  mix.setPairChoice("short");
  QCOMPARE(player.mixDuration(), 2.);
  mix.setPairChoice("auto");
  QCOMPARE(player.mixDuration(), mix.duration());
  QVERIFY(mix.previewPair());
  player.enqueue(tracks[3].toMap(), true);
  QTRY_COMPARE(mix.pair(), "local:0\nlocal:3");
  QTRY_VERIFY_WITH_TIMEOUT(mix.ready(), 8000);
  QVERIFY(mix.previewPair());
  QCOMPARE(player.track().value("id"), "local:0");
  player.seek(player.mixStart() - 1.2);
  QTRY_VERIFY_WITH_TIMEOUT(player.crossfadeActive(), 5000);
  QVERIFY(player.m_audioEngineOutput.adaptiveMixActive());
  mix.setIntensity(70);
  QVERIFY(player.crossfadeActive());
  QVERIFY(mix.previewPair());
  QCOMPARE(player.transitionTrack().value("id"), "local:3");
  QTRY_COMPARE_WITH_TIMEOUT(player.track().value("id"), "local:3", 8000);
  QTRY_COMPARE(mix.pair(), "local:3\nlocal:1");
  QVERIFY(mix.previewPair());
}

void PlaybackRecoveryTest::previewMixFailure() {
  QTemporaryDir media;
  Session session;
  auto &player = session.playback;
  auto &mix = player.m_adaptiveMix;
  if (!mix.available()) QSKIP("Preview mixer unavailable");
  auto tracks = queueAudioFiles(media, 60);
  QCOMPARE(tracks.size(), 5);
  mix.setMode("adaptive");
  player.setCrossfadeEnabled(true);
  player.m_queue = tracks.mid(1, 1);
  player.m_orderedQueue = player.m_queue;
  player.startTrack(tracks.first().toMap());
  QTRY_VERIFY_WITH_TIMEOUT(mix.standardFallback(), 8000);
  QVERIFY(!mix.ready());
  QCOMPARE(player.mixDuration(), 3.);
  QCOMPARE(player.mixStart(), 57.);
  player.seek(56.);
  QTRY_VERIFY_WITH_TIMEOUT(player.crossfadeActive(), 4000);
  QVERIFY(!player.m_audioEngineOutput.adaptiveMixActive());
  QTRY_COMPARE_WITH_TIMEOUT(player.track().value("id"), "local:1", 6500);
}

void PlaybackRecoveryTest::playlistDjPlayback() {
  QTemporaryDir media;
  Session session;
  auto &p = session.playback;
  auto &mix = p.m_adaptiveMix;
  if (!p.djMixesAvailable()) QSKIP("DJ mixer unavailable");
  const auto tracks = queueAudioFiles(media, 60);
  writeTestPulses(tracks);
  p.ensurePlaybackBackend();
  p.m_audioEngineOutput.setMasterVolume(0);
  p.m_queue = p.m_orderedQueue = tracks.mid(1, 3);
  p.startTrack(tracks.front().toMap());
  QSignalSpy discovery(&p, &PlaybackController::needDjCandidates);
  p.setDjMixes(true);
  QVERIFY(p.crossfadeEnabled() && !p.djSessionActive() && !p.bestMixSorted());
  QTRY_VERIFY_WITH_TIMEOUT(!mix.preparing() && mix.previewPair(), 12000);
  QVERIFY2(mix.ready(), qPrintable(mix.status()));
  QCOMPARE(mix.mixStyleChoice(), "dj");
  QCOMPARE(p.queue(), tracks.mid(1, 3));
  QVERIFY(mix.refining());
  p.seek(p.mixStart() - 1.2);
  QVERIFY(mix.locked() && !mix.refining());
  QTRY_VERIFY_WITH_TIMEOUT(p.crossfadeActive(), 5000);
  QVERIFY(p.m_audioEngineOutput.adaptiveMixActive());
  QVERIFY(p.renderedMix());
  QVERIFY(mix.measuredOverlap() >= 0. && mix.measuredOverlap() <= mix.duration());
  QVERIFY(p.m_dj.pending.value("playlist").toBool());
  QVERIFY(p.djSessionTransition().isEmpty());
  p.setDjMixes(false);
  QVERIFY(p.m_dj.pending.isEmpty());
  QVERIFY(p.crossfadeActive() && mix.previewPair());
  QTRY_COMPARE_WITH_TIMEOUT(p.track().value("id"), "local:1", 24000);
  QTRY_VERIFY(!p.djMixes());
  QVERIFY(p.djSessionTransition().isEmpty());
  QVERIFY(!p.crossfadeEnabled());
  QCOMPARE(p.queue(), tracks.mid(2, 2));
  QVERIFY(discovery.isEmpty());
}

void PlaybackRecoveryTest::playlistDjBlendDiagram() {
  QTemporaryDir media;
  Session session;
  auto &p = session.playback;
  auto &mix = p.m_adaptiveMix;
  if (!p.djMixesAvailable()) QSKIP("DJ mixer unavailable");
  const auto tracks = queueAudioFiles(media, 60);
  auto wave = silentWave(60);
  for (int i = 0; i < 60 * 8000; ++i)
    qToLittleEndian<qint16>(qRound(4500 * std::sin(i * .15707963268)), wave.data() + 44 + i * 2);
  for (const auto &track : tracks.mid(0, 2)) {
    QFile file(track.toMap().value("localPath").toString());
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(wave), wave.size());
  }
  p.ensurePlaybackBackend();
  p.m_audioEngineOutput.setMasterVolume(0);
  p.setDjMixes(true);
  p.m_queue = p.m_orderedQueue = tracks.mid(1, 1);
  p.startTrack(tracks.front().toMap());
  QTRY_VERIFY_WITH_TIMEOUT(mix.ready(), 12000);
  QVERIFY(p.renderedMix() && !mix.earlyBeatmatch());
  const auto diagram = mix.mixDiagram();
  QCOMPARE(diagram.value("overlap").toDouble(), mix.measuredOverlap());
  QVERIFY(mix.measuredOverlap() > 0 && mix.measuredOverlap() < mix.duration());
  for (const auto *key : {"outgoing", "incoming", "shared", "outGain", "inGain"})
    QCOMPARE(diagram.value(key).toList().size(), 72);
  QCOMPARE(diagram.value("inGain").toList().front().toInt(), 0);
  QCOMPARE(diagram.value("outGain").toList().back().toInt(), 0);
  p.seek(p.mixStart() - 1.2);
  QTRY_VERIFY_WITH_TIMEOUT(p.crossfadeActive(), 5000);
  QCOMPARE(mix.mixDiagram(), diagram);
  const auto duration = mix.duration(), overlap = mix.measuredOverlap();
  QVERIFY(p.djSessionTransition().isEmpty());
  QSignalSpy changes(&p, &PlaybackController::djSessionChanged);
  QTRY_COMPARE_WITH_TIMEOUT(p.track().value("id"), "local:1", 16000);
  QTRY_VERIFY(mix.mixDiagram().isEmpty());
  QVERIFY(!changes.isEmpty() && !p.djSessionActive());
  const auto completed = p.djSessionTransition();
  QVERIFY(completed.value("playlist").toBool());
  QCOMPARE(completed.value("method"), diagram.value("method"));
  QCOMPARE(completed.value("duration").toDouble(), duration);
  QCOMPARE(completed.value("overlapSeconds").toDouble(), overlap);
  const auto queue = p.queue();
  p.rateDjTransition(5);
  QCOMPARE(p.djSessionTransition().value("vote").toInt(), 5);
  QCOMPARE(p.queue(), queue);
  QVERIFY(!p.djSessionActive() && !p.bestMix()->busy());
  p.playSong(tracks[2].toMap());
  QVERIFY(p.djSessionTransition().isEmpty());
}

void PlaybackRecoveryTest::playlistDjFallback() {
  QTemporaryDir media;
  Session session;
  auto &p = session.playback;
  if (!p.djMixesAvailable()) QSKIP("DJ mixer unavailable");
  const auto tracks = queueAudioFiles(media, 60);
  p.setDjMixes(true);
  p.m_queue = p.m_orderedQueue = tracks.mid(1);
  p.startTrack(tracks.front().toMap());
  QTRY_VERIFY_WITH_TIMEOUT(p.m_adaptiveMix.standardFallback(), 12000);
  p.verifyDjHead();
  QVERIFY(!p.djSessionActive() && !p.bestMix()->busy());
  QCOMPARE(p.queue(), tracks.mid(1));
  QCOMPARE(p.mixDuration(), 3.);
  p.setCrossfadeEnabled(false);
  QVERIFY(!p.djMixes() && !p.crossfadeEnabled());
}

void PlaybackRecoveryTest::playlistDjPreloadedStart() {
  Session session;
  auto &p = session.playback;
  if (!p.djMixesAvailable()) QSKIP("DJ mixer unavailable");
  QTemporaryDir media;
  const auto tracks = queueAudioFiles(media, 60);
  p.ensurePlaybackBackend();
  p.m_audioEngineOutput.setMasterVolume(0);
  p.setDjMixes(true);
  QVERIFY(!p.gaplessEnabled());
  p.m_queue = p.m_orderedQueue = tracks.mid(1, 2);
  p.startTrack(tracks.front().toMap());
  QVERIFY(p.m_preparedTrack.isEmpty());
  QTRY_VERIFY_WITH_TIMEOUT(p.m_nextPlayer->isSeekable(), 5000);
  QVERIFY(p.position() >= .4);
  const auto ready = p.m_nextPlayer;
  QSignalSpy sources(ready, &QMediaPlayer::sourceChanged);
  p.next();
  QCOMPARE(p.m_player, ready);
  QCOMPARE(p.track().value("id"), "local:1");
  QCOMPARE(p.queue(), tracks.mid(2, 1));
  QVERIFY(sources.isEmpty());
  QTRY_VERIFY(p.playing() && p.position() > 0.);
  QVERIFY(p.position() < 2.);
  QVERIFY(!p.djSessionActive() && invocations.isEmpty());
}

void PlaybackRecoveryTest::playlistDjCancelAnalysis() {
  Session session;
  auto &p = session.playback;
  if (!p.djMixesAvailable()) QSKIP("DJ mixer unavailable");
  QTemporaryDir media;
  const auto tracks = queueAudioFiles(media, 60);
  writeTestPulses(tracks);
  p.ensurePlaybackBackend();
  p.m_audioEngineOutput.setMasterVolume(0);
  p.setDjMixes(true);
  p.m_queue = p.m_orderedQueue = tracks.mid(1, 2);
  p.startTrack(tracks.front().toMap());
  QTRY_VERIFY_WITH_TIMEOUT(p.m_adaptiveMix.preparing(), 5000);
  p.playSong(tracks[3].toMap());
  QCOMPARE(p.track().value("id"), "local:3");
  QTRY_VERIFY(p.playing() && p.position() > 0.);
  QVERIFY(!p.m_adaptiveMix.hasPair());
  QVERIFY(!p.renderedMix());
  QCOMPARE(p.m_adaptiveMix.measuredOverlap(), -1.);
  p.enqueue(tracks[4].toMap(), true);
  QTRY_VERIFY_WITH_TIMEOUT(p.m_adaptiveMix.ready(), 10000);
  QCOMPARE(p.m_adaptiveMix.pair(), "local:3\nlocal:4");
}
