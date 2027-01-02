// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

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
  mix->resetSession();
  QVERIFY(!mix->auditioning() && mix->djPairs().isEmpty());
}
