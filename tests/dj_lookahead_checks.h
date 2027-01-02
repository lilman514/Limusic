// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "playback/dj_live_candidates.h"

void PlaybackRecoveryTest::djLookahead() {
  Session session;
  QVERIFY(session.auth.setSession("SAPISID=fixture; SID=fixture"));
  session.provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
  auto &p = session.playback;
  QSignalSpy requests(&p, &PlaybackController::needDjCandidates);
  QVariantList songs;
  for (int i = 0; i < 20; ++i) songs.append(djSong(QString("song-%1").arg(i)));
  const auto opening = songs.mid(1, 8);
  const auto edge = [](int from, int to, double fit) {
    return QJsonArray{from, to, 155, 24, true, 10, 18, .8, true, .8, .75, fit};
  };
  const auto finish = [&](std::initializer_list<QJsonArray> edges) {
    QJsonArray pairs;
    for (const auto &edge : edges) pairs.append(edge);
    const auto batch = p.bestMix()->snapshot();
    QList<int> order;
    for (int i = 0; i < batch.size(); ++i) order.append(i);
    p.bestMix()->cancel();
    p.acceptDjOrder(batch, order, pairs);
  };
  const auto anotherRound = [&] {
    QVERIFY(p.m_dj.retry && p.m_dj.backgroundRetry);
    const int ticket = p.m_dj.retry;
    p.refillDjQueue();
    QCOMPARE(p.m_dj.retry, ticket);
    QVERIFY(!p.bestMix()->busy());
    p.m_dj.retry = 0;
    p.refillDjQueue();
    QVERIFY(p.bestMix()->busy());
    QCOMPARE(p.bestMix()->anchorId(), "song-8");
    QCOMPARE(p.bestMix()->snapshot().size(), 2);
    QCOMPARE(p.queue(), opening);
    QCOMPARE(p.m_orderedQueue, opening);
  };

  QVERIFY(p.startPreparedDjSession(songs, true, false, 8));
  QCOMPARE(p.queue(), opening);
  QCOMPARE(p.bestMix()->snapshot(), songs.mid(9, 2));
  QVERIFY(p.djSearchStatus().contains("Comparing"));
  finish({});
  QVERIFY(p.m_dj.contender.song.isEmpty());
  QVERIFY(p.djSearchStatus().contains("8 up next"));
  anotherRound();
  finish({edge(0, 1, .6), edge(0, 2, .8)});
  QCOMPARE(p.m_dj.contender.song, songs.at(12).toMap());
  QCOMPARE(p.djSessionTracks(), songs.mid(0, 9));
  QVERIFY(p.djSearchStatus().contains("Next match ready"));
  auto copy = p.m_dj.contender.song;
  copy["id"] = "video-reupload";
  p.addDjCandidates({copy});
  QVERIFY(!p.m_dj.pool.contains(copy));
  anotherRound();
  finish({edge(0, 1, .4)});
  QCOMPARE(p.m_dj.contender.song, songs.at(12).toMap());
  anotherRound();
  finish({edge(0, 1, .99)});
  QCOMPARE(p.m_dj.contender.song, songs.at(15).toMap());
  QVERIFY(requests.isEmpty());
  p.m_loading = false;
  p.next();
  QCOMPARE(p.track().value("id"), "song-1");
  QCOMPARE(p.queue(), opening.mid(1) + QVariantList{songs.at(15)});
  QCOMPARE(p.m_orderedQueue, p.queue());
  QVERIFY(p.m_dj.contender.song.isEmpty());
  p.m_dj.retry = 0;
  p.refillDjQueue();
  QCOMPARE(p.bestMix()->anchorId(), "song-15");
  finish({edge(0, 1, .8)});
  const auto rejected = p.m_dj.contender.song;
  p.m_dj.rejected.insert("song-15\n" + rejected.value("id").toString());
  p.m_loading = false;
  p.next();
  QCOMPARE(p.queue().size(), 7);
  QVERIFY(!p.queue().contains(rejected));
  QVERIFY(p.m_dj.contender.song.isEmpty());

  // A buffered set can hold a simple option and check a fresh batch.
  QVERIFY(p.startPreparedDjSession(songs, true, false, 2));
  const auto fallback = p.bestMix()->snapshot().first().toMap();
  finish({edge(0, 1, .33)});
  QCOMPARE(p.m_dj.contender.song, fallback);
  QCOMPARE(p.queue(), opening.mid(0, 2));
  p.m_dj.retry = 0;
  p.refillDjQueue();
  QVERIFY(p.bestMix()->busy());
  QCOMPARE(p.bestMix()->anchorId(), "song-2");
  const auto remix = p.bestMix()->snapshot().first().toMap();
  QVERIFY(remix != fallback);
  finish({edge(0, 1, .90)});
  p.m_dj.retry = 0;
  p.refillDjQueue();
  QCOMPARE(p.queue(), opening.mid(0, 2) + QVariantList{remix});
  QVERIFY(p.startPreparedDjSession(songs, true, false, 2));
  finish({edge(0, 1, .33)});
  p.m_dj.retry = 0;
  p.refillDjQueue();
  finish({});
  p.m_dj.retry = 0;
  p.refillDjQueue();
  QCOMPARE(p.queue(), opening.mid(0, 2) + QVariantList{fallback});

  // A queue edit invalidates both the hidden match and an outstanding search.
  QVERIFY(p.startPreparedDjSession(songs.mid(0, 11), true, false, 8));
  finish({edge(0, 1, .8)});
  p.m_dj.retry = 0;
  p.refillDjQueue();
  QVERIFY(p.m_dj.request);
  const int request = p.m_dj.request;
  QCOMPARE(requests.last().at(0).toMap().value("id"), "song-8");
  p.removeFromQueue(7);
  QVERIFY(p.m_dj.contender.song.isEmpty());
  p.acceptDjCandidates(request, {djSong("stale")});
  QVERIFY(!p.m_dj.seen.contains("stale"));
  QCOMPARE(p.queue(), opening.mid(0, 7));

  // A buffered queue re-evaluates the new tail even if the batch contains a longer route.
  QVERIFY(p.startPreparedDjSession(songs.mid(0, 6), true, false, 2));
  finish({edge(0, 1, .8), edge(1, 2, .9), edge(2, 3, .9)});
  QCOMPARE(p.queue(), songs.mid(1, 3));
  QVERIFY(p.startPreparedDjSession(songs, true, false, 8));
  finish({edge(0, 1, .8)});
  p.m_dj.contender.settings.intensity = -1;
  p.m_loading = false;
  p.next();
  QCOMPARE(p.queue(), opening.mid(1));
  QVERIFY(p.bestMix()->busy() && p.bestMix()->snapshot().contains(songs.at(9)));
  // A new slot can open during a comparison. Only the held song can be promoted.
  QVERIFY(p.startPreparedDjSession(songs, true, false, 8));
  finish({edge(0, 1, .8)});
  anotherRound();
  const auto cancelled = p.bestMix()->snapshot();
  p.m_loading = false;
  p.next();
  QVERIFY(!p.bestMix()->busy());
  p.acceptDjOrder(cancelled, {0, 1}, {edge(0, 1, .9)});
  QCOMPARE(p.queue(), songs.mid(2, 8));
  QCOMPARE(p.m_orderedQueue, p.queue());
  QVERIFY(p.m_dj.pool.contains(cancelled.first()));
  p.stopDjSession();
  QVERIFY(!p.bestMix()->busy() && !p.m_dj.retry && p.m_dj.contender.song.isEmpty());

  // A compatibility score, even a strong one, cannot stand in for a playable mix.
  djbeat::Selection strict;
  strict.requireStems = true;
  strict.tried.insert("song-0\nsong-1");
  QVERIFY(p.startPreparedDjSession(songs.mid(0, 5), true, false, 0, {}, strict));
  finish({edge(0, 1, .3), edge(0, 2, .95), edge(1, 3, .98)});
  QVERIFY(p.queue().isEmpty() && p.m_dj.reserve.isEmpty() && p.m_dj.prepared.isEmpty());
  QCOMPARE(p.m_dj.pool, songs.mid(2, 1));
  p.m_dj.retry = 0;
  p.refillDjQueue();
  QCOMPARE(p.bestMix()->snapshot(), songs.mid(2, 1));
  finish({edge(0, 1, .30)});
  QVERIFY(p.queue().isEmpty() && p.m_dj.pool.isEmpty() && p.m_dj.stemPending.isEmpty());
  p.m_dj.retry = 0;
  p.refillDjQueue();
  QVERIFY(p.m_dj.request);
  p.stopDjSession();

  djbeat::Prepared plan;
  plan.from = "song-0";
  plan.to = "song-1";
  plan.quality = p.youtubeQuality();
  plan.intensity = p.adaptiveMix()->intensity();
  plan.round = 2;
  plan.outgoingDuration = plan.incomingDuration = 150.;
  plan.pcm = QByteArray(4 * 48000 * 8, '\0');
  plan.header = {{"refinePass", 2}, {"rate", 48000}, {"incomingRate", 48000}, {"duration", 4.},
                 {"bytes", int(plan.pcm.size())}, {"outgoingStart", 125.}, {"incomingCue", 6.},
                 {"earlyBeatmatch", true}, {"separator", "umxhq"}, {"stemMix", true}, {"stemMs", 1},
                 {"mixMethod", "live_remix"}, {"lockedRun", 4.}, {"targetBpm", 150.}, {"energyFit", .9}};
  const auto key = djbeat::planKey(plan.from, plan.to);
  strict.tried.clear();
  strict.plans.insert(key, plan);
  DjSession trial;
  trial.scanSettings = {plan.quality, plan.intensity};
  const auto audition = [&](double score, double position) {
    trial.stemTried.clear();
    QJsonArray pairs;
    pairs.append(edge(0, 1, score));
    return djlive::stemMatches(trial, plan.from, songs.mid(1, 1), pairs, {}, strict.plans, {key}, position);
  };
  QCOMPARE(audition(.9, 0.).pairs.size(), 1);
  QVERIFY(trial.stemTried.contains(key));
  QVERIFY(audition(.3, 0.).pairs.isEmpty());
  QVERIFY(audition(.9, 125.).pairs.isEmpty());
  auto following = plan;
  following.from = plan.to;
  following.to = "song-2";
  following.header.insert("outgoingStart", 12.);
  trial.prepared = strict.plans;
  trial.prepared.insert(djbeat::planKey(following.from, following.to), following);
  const auto head = songs.first().toMap();
  const auto two = songs.mid(1, 2);
  QCOMPARE(djlive::retainPlans(trial, plan.from, two, trial.scanSettings), 2);
  QCOMPARE(djlive::tailPosition(trial, head, two.mid(0, 1), 112., {}), 10.);
  // A better opening consumes the bars needed by the second handoff.
  const djlive::Handoff longer{key, 12.};
  QCOMPARE(djlive::tailPosition(trial, head, two.mid(0, 1), 112., longer), 12.);
  QCOMPARE(djlive::retainPlans(trial, plan.from, two, trial.scanSettings, longer), 1);
  QCOMPARE(trial.prepared.size(), 1);
  QVERIFY(trial.prepared.contains(key));
  QCOMPARE(djlive::tailPosition(trial, two.first().toMap(), {}, 13., {}), 13.);
  trial.scanSettings.intensity = -1;
  QVERIFY(audition(.9, 0.).pairs.isEmpty());

  QVERIFY(p.startPreparedDjSession(songs.mid(0, 4), true, false, 1, {}, strict));
  QCOMPARE(p.queue(), songs.mid(1, 1));
  QVERIFY(p.m_dj.prepared.value(key).pcm.constData() == plan.pcm.constData());
  QCOMPARE(p.bestMix()->anchorId(), plan.to);
  finish({edge(0, 1, .95)});
  QCOMPARE(p.queue(), songs.mid(1, 1));
  p.m_loading = false;
  p.next();
  QVERIFY(p.m_dj.prepared.isEmpty());
  p.stopDjSession();

}

// Exercise real scanner IPC, the preview deadline and the transition to a live search.
void PlaybackRecoveryTest::djSearchRecordings() {
  const auto path = qEnvironmentVariable("LIMUSIC_DJ_CHECK_FOLDER");
  if (path.isEmpty()) QSKIP("Optional local recording comparison");
  Session session;
  auto &p = session.playback;
  QVariantList rows;
  const auto pair = qEnvironmentVariable("LIMUSIC_DJ_CHECK_PAIR").split(',', Qt::SkipEmptyParts);
  loadDjRecordings(path, rows, pair.isEmpty() ? 18 : 50);
  if (!pair.isEmpty()) {
    QCOMPARE(pair.size(), 2);
    QVariantList chosen;
    for (const auto &index : pair)
      for (const auto &row : std::as_const(rows))
        if (row.toMap().value("index").toInt() == index.toInt()) chosen.append(row);
    QCOMPARE(chosen.size(), 2);
    rows = chosen;
  } else {
    QVERIFY(rows.size() >= 4);
  }
  const auto seed = rows.takeFirst().toMap();
  auto *mix = p.bestMix();
  bool auditioned = false;
  connect(mix, &BestMixController::changed, mix, [&] {
    if (mix->auditioning()) auditioned = true;
  });
  QSignalSpy completed(mix, &BestMixController::orderReady);
  mix->start(rows, seed, 0, BestMixController::Source::LocalOnly, {}, 50, "high", false,
             BestMixController::Search::Collection);
  QTRY_VERIFY_WITH_TIMEOUT(!mix->busy(), 100000);
  QCOMPARE(completed.size(), 1);
  QVERIFY(mix->error().isEmpty());
  int choices = 0, heard = 0, remixes = 0;
  for (const auto &item : mix->djPairs()) {
    const auto edge = item.toArray();
    QVERIFY(edge.size() == 11 || edge.size() == 12);
    if (!djbeat::viable(edge, mix->djClocks(), int(rows.size()))) continue;
    ++choices;
    if (edge.size() == 12) ++heard;
    if (djbeat::provenRemix(edge)) ++remixes;
  }
  qInfo() << "Local Auto Mix comparison" << choices << "verified links," << heard << "AI trials";
  QVERIFY(heard <= 3);
  qInfo() << "Confirmed stem arrangements" << remixes;
  if (qEnvironmentVariableIsSet("LIMUSIC_DJ_REQUIRE_REMIX")) QVERIFY(remixes > 0);
  if (qEnvironmentVariableIsSet("LIMUSIC_DJ_REQUIRE_STEMS")) QVERIFY(auditioned && heard > 0);
  QVERIFY(invocations.isEmpty());
  QCOMPARE(mix->djPlans().size(), remixes);
  const djbeat::Selection selection{true, mix->djPlans(), mix->djTried()};
  mix->resetSession();
  QVERIFY(!mix->auditioning() && mix->djPairs().isEmpty() && mix->djPlans().isEmpty());
  if (selection.plans.isEmpty()) return;
  const auto plan = selection.plans.cbegin().value();
  const auto key = djbeat::planKey(plan.from, plan.to);
  QVERIFY(selection.plans.contains(key) && selection.tried.contains(key));
  QVERIFY(djbeat::validRender(plan.header, plan.pcm, plan.outgoingDuration, plan.incomingDuration));
  if (!qEnvironmentVariableIsSet("LIMUSIC_DJ_CHECK_HANDOFF")) return;

  rows.prepend(seed);
  const auto find = [&](const QString &id) {
    for (const auto &row : rows)
      if (row.toMap().value("id").toString() == id) return row.toMap();
    return QVariantMap{};
  };
  const QVariantList opening{find(plan.from), find(plan.to)};
  p.ensurePlaybackBackend();
  p.m_audioEngineOutput.setMasterVolume(0);
  p.setStreamQuality(plan.quality);
  auto &live = p.m_adaptiveMix;
  live.setIntensity(plan.intensity);
  QVERIFY(!p.startPreparedDjSession(opening, false, false, 1, {}, {true, {}, {}}));
  QSignalSpy finished(&p.m_audioEngineOutput, &AudioEngineOutput::crossfadeFinished);
  QElapsedTimer clock;
  clock.start();
  QVERIFY(p.startPreparedDjSession(opening, false, false, 1, {}, selection));
  QCOMPARE(p.queue().size(), 1);
  QTRY_VERIFY_WITH_TIMEOUT(live.ready(), 7000);
  QVERIFY(live.refining() && p.renderedMix() && live.earlyBeatmatch());
  QCOMPARE(live.pair(), key);
  QVERIFY(live.pcm() == plan.pcm);
  QCOMPARE(live.refinementPass(), plan.round);
  QCOMPARE(live.outgoingStart(), plan.header["outgoingStart"].toDouble());
  QCOMPARE(live.incomingCue(), plan.header["incomingCue"].toDouble());
  qInfo() << "Prepared audio identical at playback after" << clock.elapsed()
          << "ms | pass" << live.refinementPass() << "| overlap" << live.measuredOverlap();
  const double resume = live.incomingCue() + live.duration();
  QTRY_VERIFY_WITH_TIMEOUT(!live.comparisonStage().isEmpty(), 9500);
  QVERIFY(live.ready() && live.pcm() == plan.pcm);
  live.lockPlan();
  p.seek(live.outgoingStart() - 4.);
  QTRY_VERIFY_WITH_TIMEOUT(p.crossfadeActive(), 10000);
  QVERIFY(p.m_audioEngineOutput.adaptiveMixActive());
  QVERIFY(live.pcm() == plan.pcm);
  QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 35000);
  QCOMPARE(p.track().value("id").toString(), plan.to);
  QVERIFY(p.playing() && p.errorMessage().isEmpty());
  qInfo() << "Prepared handoff complete | resume error" << p.position()-resume;
  QVERIFY(qAbs(p.position() - resume) < .65);
  QVERIFY(invocations.isEmpty());
  if (!qEnvironmentVariableIsSet("LIMUSIC_DJ_CHECK_REFILL")) return;

  p.stop();
  QVERIFY(p.startPreparedDjSession(opening, false, false, 0, {}, {true, {}, {}}));
  QVERIFY(p.queue().isEmpty() && p.m_dj.prepared.isEmpty());
  QTRY_VERIFY_WITH_TIMEOUT(!p.queue().isEmpty(), 60000);
  QCOMPARE(p.queue().size(), 1);
  QVERIFY(p.m_dj.prepared.contains(key));
  QTRY_VERIFY_WITH_TIMEOUT(live.ready(), 6000);
  QVERIFY(live.pcm() == p.m_dj.prepared.value(key).pcm && live.refining());
  qInfo() << "Background stem plan adopted without rebuilding" << live.mixStyle() << live.measuredOverlap();
  QVERIFY(invocations.isEmpty());
}
