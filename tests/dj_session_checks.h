// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "playback/dj_beat_order.h"

namespace {
QVariantMap djSong(const QString &id, int tempo = 0, QString source = "liked") {
  return {{"id", id}, {"title", id}, {"artist", "Artist " + id}, {"type", "song"},
          {"durationSeconds", 150}, {"djSource", source}, {"djLiked", source == "liked"}, {"bpm", tempo}};
}
} // namespace

void PlaybackRecoveryTest::djSessionQueue() {
  Session session;
  QVERIFY(session.auth.setSession("SAPISID=fixture; SID=fixture"));
  session.provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
  auto &p = session.playback;
  p.setAutoplayEnabled(true);
  p.setShuffleEnabled(true);
  p.setRepeatMode("one");
  QSignalSpy refill(&p, &PlaybackController::needDjCandidates);
  const auto a = djSong("A", 124);
  const auto b = djSong("B", 124, "playlist");
  const auto other = djSong("C", 93);
  const auto radio = djSong("radio", 124, "suggestion");
  const auto preview = p.djPreviewOrder({a, other, b, radio, b, a});
  QCOMPARE(preview, QVariantList({a, b, radio, other}));
  QVERIFY(p.startDjSession(preview, true));
  QVERIFY(p.djSessionActive() && !p.djSessionFrozen() && !p.djPlaylist());
  QVERIFY(p.m_playlistId.isEmpty() && !p.m_autoplayRequest);
  QCOMPARE(p.track().value("id"), "A");
  QVERIFY(p.queue().isEmpty() && p.m_orderedQueue.isEmpty());
  QCOMPARE(p.djSessionTracks(), QVariantList{a});
  QVERIFY(!p.canGoNext());
  QVERIFY(p.crossfadeEnabled() && !p.shuffleEnabled() && p.repeatMode() == "off");
  QVERIFY(p.bestMix()->busy());
  QCOMPARE(p.bestMix()->snapshot(), preview.mid(1));
  p.toggleBestMix();
  QVERIFY(p.bestMix()->busy());
  QVERIFY(!p.djSearchStatus().isEmpty());
  const auto snapshot = p.bestMix()->snapshot();
  p.bestMix()->cancel();
  // No edge from the current song, even though the remaining pair is compatible.
  QJsonArray otherLinks;
  otherLinks.append(QJsonArray{1, 2, 124, 8, true, 8, 12});
  p.acceptDjOrder(snapshot, {0, 1, 2}, otherLinks);
  QVERIFY(p.queue().isEmpty());
  QVERIFY(p.m_dj.retry && refill.isEmpty());
  QCOMPARE(p.m_dj.reserve.size(), 2);
  p.m_loading = false;
  p.next();
  QCOMPARE(p.track().value("id"), "B");
  QCOMPARE(p.queue(), QVariantList{radio});
  QVERIFY(p.m_dj.reserve.isEmpty());
  p.stopDjSession();
  refill.clear();
  QVERIFY(!p.djSessionActive() && p.djSessionTracks().isEmpty());
  QVERIFY(p.shuffleEnabled() && p.repeatMode() == "one");
  QVERIFY(!p.djMixes() && !p.crossfadeEnabled());

  auto pin = a;
  pin.insert("djSingleSong", true);
  pin.insert("djAnchors", QVariantList{a});
  pin.insert("djGenres", QStringList{"House"});
  pin.insert("djExcluded", QStringList{"removed"});
  QVERIFY(p.startDjSession({pin, radio}, false));
  QVERIFY(p.queue().isEmpty());
  QCOMPARE(refill.size(), 1);
  const int request = refill.last().at(2).toInt();
  const auto seed = refill.last().at(0).toMap();
  QCOMPARE(seed.value("djRound").toInt(), 0);
  QCOMPARE(seed.value("djGenres").toStringList(), QStringList{"House"});
  QVERIFY(!refill.last().at(1).toBool());
  p.acceptDjCandidates(request + 1, {b});
  QVERIFY(!p.bestMix()->busy());
  p.acceptDjCandidates(request, {a, b, radio, djSong("removed")});
  QCOMPARE(p.bestMix()->snapshot(), QVariantList{b});
  QVERIFY(p.queue().isEmpty());
  p.playCollection({b, a}, 0);
  QVERIFY(!p.djSessionActive() && !p.bestMix()->busy());
  QCOMPARE(p.track().value("id"), "B");

  QVariantList pool;
  for (int i = 0; i < 40; ++i) pool.append(djSong(QString("candidate-%1").arg(i)));
  QVERIFY(p.startDjSession(pool, true));
  QVERIFY(p.bestMix()->busy());
  QCOMPARE(p.bestMix()->snapshot().size(), 8);
  QVERIFY(p.queue().isEmpty());
  QCOMPARE(p.m_dj.pool.size(), 31);
  for (int target : {12, 18, 26, 34, 34}) {
    const auto old = p.bestMix()->snapshot();
    p.bestMix()->cancel();
    p.acceptDjOrder(old, {}, {});
    QCOMPARE(p.m_dj.sampleSize(), target);
    if (p.m_dj.request) {
      const auto seed = refill.last().at(0).toMap();
      QVERIFY(seed.value("djBreadth").toInt() >= 1);
      QVariantList extra;
      for (int i = 0; i < 65; ++i) extra.append(djSong(QString("round-%1-%2").arg(p.m_dj.round).arg(i)));
      p.acceptDjCandidates(p.m_dj.request, extra);
    }
    p.m_dj.retry = 0;
    p.refillDjQueue();
    if (p.m_dj.request && p.m_dj.pool.size() < 34) {
      QVariantList extra;
      for (int i = 0; i < 65; ++i) extra.append(djSong(QString("more-%1-%2").arg(p.m_dj.round).arg(i)));
      p.acceptDjCandidates(p.m_dj.request, extra);
    }
    QCOMPARE(p.bestMix()->snapshot().size(), target);
    QVERIFY(p.queue().isEmpty());
  }
  p.stopDjSession();
  for (const auto &entry : invocations) {
    QVERIFY(!entry.method.startsWith("library.playlist."));
    QVERIFY(entry.method != "library.like.set");
  }
}

void PlaybackRecoveryTest::djSessionBestMix() {
  const QJsonArray weak{0, 1, 120, 8, true, 9, 13, .05}, strong{0, 2, 120, 8, true, 9, 13, .95};
  QCOMPARE(djbeat::chain({0, 1}, {weak, strong}, {}, 1).order, QList<int>{1});
  const QJsonArray early{0, 1, 120, 8, true, 14, 18}, late{0, 2, 120, 8, true, 4, 8, 1.};
  QCOMPARE(djbeat::chain({1, 0}, {early, late}, {}, 1).order, QList<int>{0});
  for (const auto &invalid : QJsonArray{-1., 1.01, "1", true, QJsonValue::Null}) {
    auto malformed = strong;
    malformed[7] = invalid;
    QVERIFY(!djbeat::viable(malformed, {}, 2));
  }
  Session session;
  QVERIFY(session.auth.setSession("SAPISID=fixture; SID=fixture"));
  session.provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
  auto &p = session.playback;
  const auto a = djSong("seed"), b = djSong("B"), c = djSong("C"), d = djSong("D");
  const QVariantList set{a, b, c, d};
  for (const auto &quality : {QStringLiteral("saver"), QStringLiteral("normal"), QStringLiteral("high")}) {
    invocations.clear();
    p.bestMix()->start({djSong("Live Performance"), b}, a, 0, BestMixController::Source::Library, {}, 50, quality);
    QCOMPARE(invocations.size(), 2);
    for (const auto &request : std::as_const(invocations)) {
      QCOMPARE(request.payload.value("streamQuality").toString(), quality);
      QVERIFY(request.payload.value("track").toObject().value("id") != "Live Performance");
    }
    p.bestMix()->cancel();
  }
  QVariantList preview{a};
  QSet<QString> checked;
  for (int i = 0; i < 20; ++i) {
    const auto row = djSong(QStringLiteral("checked%1").arg(i));
    preview.append(row);
    checked.insert(row.value("id").toString());
  }
  for (int i = 0; i < 20; ++i) preview.append(djSong(QStringLiteral("new%1").arg(i)));
  QVERIFY(p.startPreparedDjSession(preview, true, false, 0, checked));
  QVERIFY(p.queue().isEmpty());
  QCOMPARE(p.m_dj.checked, checked);
  QCOMPARE(p.bestMix()->snapshot(), preview.mid(21, 18));
  bool checkedQuality = false;
  for (const auto &request : std::as_const(invocations)) {
    if (request.method != "playback.resolve" ||
        !request.payload.value("track").toObject().value("id").toString().startsWith("new")) continue;
    QCOMPARE(request.payload.value("streamQuality").toString(), p.youtubeQuality());
    checkedQuality = true;
  }
  QVERIFY(checkedQuality);
  QCOMPARE(p.m_dj.pool, preview.mid(39) + preview.mid(1, 20));
  QVERIFY(p.startPreparedDjSession(set, true, false, 2));
  QCOMPARE(p.queue(), QVariantList({b, c}));
  QCOMPARE(p.m_orderedQueue, p.queue());
  QCOMPARE(p.bestMix()->snapshot(), QVariantList({d}));
  p.adaptiveMix()->failPair("seed\nB", "Transient read error");
  p.verifyDjHead();
  QCOMPARE(p.m_dj.retriedPair, "seed\nB");
  QVERIFY(p.m_dj.rejected.isEmpty());
  QVERIFY(!p.startPreparedDjSession({a, b, b, c}, true, false, 2));
  QCOMPARE(p.queue(), QVariantList({b, c}));
  QVERIFY(p.startDjSession(set, true));
  const auto batch = p.bestMix()->snapshot();
  QCOMPARE(batch, set.mid(1));
  QVERIFY(p.queue().isEmpty());
  p.bestMix()->cancel();
  const QJsonArray verified{QJsonArray{0, 2, 120, 8, true, 10, 14},
                            QJsonArray{2, 1, 123, 8, false, 8, 12},
                            QJsonArray{1, 3, 124, 8, true, 1, 4}};
  p.acceptDjOrder(batch, {2, 1, 0}, verified);
  QCOMPARE(p.queue(), QVariantList({c, b}));
  QCOMPARE(p.djSessionTracks(), QVariantList({a, c, b}));
  QCOMPARE(p.m_orderedQueue, p.queue());
  p.acceptDjOrder(batch, {0, 1, 2}, verified);
  QCOMPARE(p.queue(), QVariantList({c, b}));
  p.removeFromQueue(0);
  QVERIFY(p.queue().isEmpty());
  QCOMPARE(p.djSessionTracks(), QVariantList{a});
  p.enqueue(d, true);
  QVERIFY(p.queue().isEmpty());
  p.stopDjSession();
  p.acceptDjOrder(batch, {2, 1, 0}, verified);
  QVERIFY(p.queue().isEmpty());
  QVERIFY(p.startDjSession(set, true, true));
  QVERIFY(!p.bestMix()->busy());
  p.bestMix()->orderReady(set.mid(1), {1, 0, 2});
  QCOMPARE(p.djSessionTracks(), set);
  const auto recording = [](const QString &id, const QString &title) {
    auto row = djSong(id);
    row["artist"] = "Saraunh0ly";
    row["title"] = title;
    row["durationSeconds"] = 134;
    return row;
  };
  auto solo = recording("solo", "Pucci"), group = recording("group", "Pucci");
  solo["artist"] = "41";
  group["artist"] = "TaTa, Zeddy Will, 41 & Kyle Richh";
  group.remove("durationSeconds");
  QCOMPARE(p.djPreviewOrder({solo, group}), QVariantList{solo});
  const auto original = recording("audio", "som1callsomebody");
  auto video = recording("video", "saraunh0ly - some1callsombody - official musick video");
  video["type"] = "video";
  video["artist"] = "saraunh0ly";
  const auto upload = recording("upload", "saraunh0ly - some1callsombody - official music video");
  const auto alternate = recording("other-id", "some1callsomebody");
  const auto distinct = recording("distinct", "a different song");
  const auto sameId = recording("audio", "other metadata");
  const QVariantList versions{original, video, upload, alternate, sameId, distinct};
  QCOMPARE(p.djPreviewOrder(versions), QVariantList({original, distinct}));
  QVERIFY(p.startDjSession(versions, true));
  QCOMPARE(p.bestMix()->snapshot(), QVariantList{distinct});
  QVERIFY(p.startDjSession({a, video, distinct}, true));
  const auto pending = p.bestMix()->snapshot();
  p.bestMix()->cancel();
  p.m_cyclePlayed = {original};
  p.acceptDjOrder(pending, {0, 1}, QJsonArray{QJsonArray{0, 1, 120, 8, true, 8, 12},
                                             QJsonArray{1, 2, 120, 8, true, 8, 12}});
  QVERIFY(p.queue().isEmpty() && p.m_dj.reserve.isEmpty());
  p.addDjCandidates({alternate, upload});
  QVERIFY(p.m_dj.pool.isEmpty());
  QVERIFY(p.startDjSession(versions, true, true));
  QCOMPARE(p.djSessionTracks(), versions);
}

#include "playlist_dj_checks.h"

void PlaybackRecoveryTest::djSessionLibraryCheck() {
  const auto path = qEnvironmentVariable("LIMUSIC_DJ_CHECK_FOLDER");
  if (path.isEmpty()) QSKIP("Optional local recording comparison");
  Session session;
  auto &p = session.playback;
  QVariantList set;
  loadDjRecordings(path, set, 51);
  QVERIFY(set.size() >= 3);
  // Keep both audio devices and the service resolver idle during the local comparison.
  p.m_loading = true;
  const int seed = qEnvironmentVariableIntValue("LIMUSIC_DJ_SEED_INDEX");
  QVERIFY(seed >= 0 && seed < set.size());
  p.m_track = set.takeAt(seed).toMap();
  p.m_track.remove("durationSeconds"); // Home cards may have no listed length.
  p.m_dj.active = true;
  QSignalSpy sorted(p.bestMix(), &BestMixController::orderReady);
  const bool grow = qEnvironmentVariableIsSet("LIMUSIC_DJ_GROW_CHECK");
  if (grow) p.m_dj.pool = set;
  QJsonArray order{p.track().value("index").toInt()};
  QSet<int> analyzed;
  do {
    const auto saved = p.queue();
    sorted.clear();
    if (grow) {
      p.m_dj.retry = 0; // Skip the retry timer between local batches.
      p.refillDjQueue();
      const auto before = analyzed.size();
      for (const auto &row : p.bestMix()->snapshot()) analyzed.insert(row.toMap().value("index").toInt());
      QVERIFY(analyzed.size() - before <= p.m_dj.sampleSize());
      QVERIFY(p.bestMix()->snapshot().size() <= 50);
    } else {
      p.startDjBestMix(p.track(), set);
    }
    QTRY_VERIFY_WITH_TIMEOUT(!p.bestMix()->busy(), 150000);
    QVERIFY2(!sorted.isEmpty(), qPrintable(p.bestMix()->error()));
    if (saved.isEmpty()) QVERIFY(p.bestMix()->djAnchorMeasured());
    QVERIFY(invocations.isEmpty());
    QCOMPARE(p.queue(), p.m_orderedQueue);
    QCOMPARE(p.queue().mid(0, saved.size()), saved);
    int previous = 0;
    const auto pairs = p.bestMix()->djPairs();
    const auto chain = p.queue().mid(saved.size());
    for (const auto &track : chain) {
      const int index = p.bestMix()->snapshot().indexOf(track) + 1;
      QVERIFY(index > 0 && !order.contains(track.toMap().value("index").toInt()));
      bool found = false;
      for (const auto &item : pairs) {
        const auto edge = item.toArray();
        if (edge.at(0).toInt() == previous && edge.at(1).toInt() == index &&
            edge.at(5).toDouble() >= 3 && edge.at(6).toDouble() >= 6) found = true;
      }
      QVERIFY(found);
      order.append(track.toMap().value("index").toInt());
      previous = index;
    }
  } while (grow && !p.m_dj.waitingForEnd && !p.m_dj.pool.isEmpty() && p.queue().size() < 8);
  qInfo().noquote() << "Local DJ order" << QJsonDocument(order).toJson(QJsonDocument::Compact);
  if (!p.queue().isEmpty()) {
    const auto verified = p.queue();
    Session candidate;
    auto &live = candidate.playback;
    live.ensurePlaybackBackend();
    live.m_audioEngineOutput.setMasterVolume(0);
    QVERIFY(live.startPreparedDjSession(QVariantList{p.track()} + verified, false, false, int(verified.size())));
    QTRY_VERIFY_WITH_TIMEOUT(live.adaptiveMix()->earlyBeatmatch() || live.queue().isEmpty(), 25000);
    QVERIFY(live.adaptiveMix()->earlyBeatmatch());
    QCOMPARE(live.queue().size(), verified.size());
    for (int i = 0; i < verified.size(); ++i)
      QCOMPARE(live.queue().at(i).toMap().value("id"), verified.at(i).toMap().value("id"));
    qInfo() << "Verified DJ queue retained after live render" << verified.size();
  }
  if (grow && !p.queue().isEmpty() && set.size() >= 3) {
    // Leave two stub resolver calls unanswered. A measured match must still reach the player.
    const auto first = p.track();
    QVariantList sample{p.queue().first()};
    for (const auto &row : set) {
      if (sample.size() == 3) break;
      if (!sample.contains(row)) sample.append(row);
    }
    p.stopDjSession();
    QHash<QString, QString> files;
    for (const auto &row : sample + QVariantList{first}) {
      const auto t = row.toMap();
      files.insert(t.value("id").toString(), t.value("localPath").toString());
    }
    const QVariantList slow{djSong("pending-1"), djSong("pending-2")};
    sorted.clear();
    p.bestMix()->start(sample + slow, first, 0, BestMixController::Source::Library, files,
                       p.adaptiveMix()->intensity());
    QTRY_VERIFY_WITH_TIMEOUT(!p.bestMix()->busy(), 15000);
    QCOMPARE(sorted.size(), 1);
    QCOMPARE(p.bestMix()->djDeferred(), slow);
    QVERIFY(!p.bestMix()->djPairs().isEmpty());
    qInfo() << "DJ match ready with two unresolved candidates";
  }
}

void PlaybackRecoveryTest::djSessionFrozen() {
  Session session;
  QVERIFY(session.auth.setSession("SAPISID=fixture; SID=fixture"));
  session.provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
  auto &p = session.playback;
  QSignalSpy refill(&p, &PlaybackController::needDjCandidates);
  p.setAutoplayEnabled(true);
  const auto a = djSong("A", 120);
  const auto b = djSong("B", 92, "suggestion");
  const auto c = djSong("C", 120);
  const QVariantList saved{a, b, c, a};
  QVERIFY(p.startDjSession(saved, false, true));
  QVERIFY(p.djSessionFrozen());
  QCOMPARE(p.djSessionTracks(), saved);
  QCOMPARE(p.queue(), saved.mid(1));
  QVERIFY(!p.startDjSession({}, true));
  QVERIFY(p.djSessionActive());
  QVERIFY(p.startDjSession({a}, true, true));
  QVERIFY(!p.canGoNext() && !p.m_autoplayRequest && refill.isEmpty());
  p.clearQueue();
  QVERIFY(!p.djSessionActive());
  QVERIFY(p.startDjSession(saved, false, true));
  p.playSong(c);
  QVERIFY(!p.djSessionActive());
  QCOMPARE(p.track().value("id"), "C");
  QVERIFY(p.startDjSession(saved, false, true));
  session.auth.accountChanged();
  QVERIFY(!p.djSessionActive() && p.queue().isEmpty() && p.track().isEmpty());
}

void PlaybackRecoveryTest::djSessionRatings() {
  const auto a = djSong("A");
  const auto b = djSong("B");
  const auto c = djSong("C", 125);
  {
    Session session;
    const QVariantMap live{{"bpm", 0}, {"energy", .14}, {"pulse", .9}, {"bass", .7}};
    const QVariantMap weak{{"bpm", 0}, {"energy", .02}, {"pulse", .15}, {"bass", .25}};
    auto start = a, bad = b, good = c;
    start.insert("djExit", live);
    bad.insert("djEntry", weak);
    good.insert("djEntry", live);
    auto order = session.playback.djPreviewOrder({start, bad, good});
    QCOMPARE(order.size(), 3);
    QCOMPARE(order.at(1).toMap().value("id"), "C");
    QVERIFY(order.at(1).toMap().value("djMeasured").toBool());
    // Equal entrances, but only one song can carry the pulse on to the third track.
    bad.insert("djEntry", live);
    bad.insert("djExit", QVariantMap{{"bpm", 75}, {"energy", .14}, {"pulse", .9}});
    good.insert("djExit", QVariantMap{{"bpm", 125}, {"energy", .14}, {"pulse", .9}});
    bad.insert("bpm", 125);
    order = session.playback.djPreviewOrder({start, bad, good});
    QCOMPARE(order.at(1).toMap().value("id"), "C");
  }
  DjSession first;
  first.active = true;
  first.open("test-channel");
  first.pool = {c, b};
  const QVariantMap kick{{"bpm", 125}, {"energy", .15}, {"pulse", 1.}};
  first.pending = {{"from", a}, {"to", b}, {"djExit", kick}, {"djEntry", kick}};
  first.complete();
  const auto id = first.transition.value("id").toString();
  QVERIFY(!id.isEmpty());
  first.rate(5);
  QCOMPARE(first.choose({a}), b);
  DjSession restored;
  restored.active = true;
  restored.open("test-channel");
  restored.pool = {c, b};
  QCOMPARE(restored.choose({a}), b);
  restored.pending = {{"from", b}, {"to", a}};
  restored.complete();
  QCOMPARE(restored.transition.value("vote"), 0);
  restored.pending = {{"from", a}, {"to", b}};
  restored.complete();
  QVERIFY(restored.transition.value("id").toString() != id);
  QCOMPARE(restored.transition.value("vote"), 5);
  restored.rate(1);
  QCOMPARE(restored.choose({a}), c);
  restored.rate(0);
  QVERIFY(restored.votes.isEmpty());
  const QVariantMap quiet{{"bpm", 125}, {"energy", .02}, {"pulse", .25}};
  restored.pending = {{"from", a}, {"to", b}, {"djExit", kick}, {"djEntry", quiet}};
  restored.complete();
  restored.rate(5);
  QCOMPARE(restored.choose({a}), c);
  restored.pending = {{"from", a}, {"to", b}, {"djExit", kick}, {"djEntry", kick}};
  restored.complete();
  restored.rate(0);
  QCOMPARE(restored.choose({a}), b);
  DjSession other;
  other.open("another-channel");
  QVERIFY(other.edges.isEmpty() && other.votes.isEmpty());

  other.discover = true;
  auto preferred = djSong("match", 0, "suggestion");
  preferred.insert("djFit", .87);
  auto sameArtist = djSong("feature");
  sameArtist.insert("artist", "ARTIST A (feat. Guest)");
  sameArtist.insert("djFit", .95);
  auto favorite = djSong("unrelated");
  favorite.insert("djFit", .52);
  other.pool = {sameArtist, favorite, preferred};
  QCOMPARE(other.choose({a}), preferred);
  sameArtist.insert("artists", QStringList{"Artist A", "Guest"});
  sameArtist.insert("artist", "Artist A, Guest");
  other.pool = {sameArtist, favorite, preferred};
  QCOMPARE(other.choose({a}), preferred);
  favorite.insert("djFit", .99);
  other.pool = {preferred, favorite};
  QCOMPARE(other.choose({a, b}), favorite);
}

void PlaybackRecoveryTest::djSessionPlayback() {
  QTemporaryDir media;
  const auto tracks = queueAudioFiles(media, 20);
  QCOMPARE(tracks.size(), 5);
  Session session;
  auto &p = session.playback;
  p.ensurePlaybackBackend();
  p.m_audioEngineOutput.setMasterVolume(0);
  p.setCrossfadeDuration(2);
  QVERIFY(p.startDjSession(tracks.mid(0, 3), false, true));
  QTRY_COMPARE(p.m_preparedTrack, tracks.at(1).toMap());
  QTRY_VERIFY(p.m_player->isSeekable());
  p.seek(17);
  QTRY_VERIFY_WITH_TIMEOUT(p.crossfadeActive(), 5000);
  QVERIFY(p.djSessionTransition().isEmpty());
  QVERIFY(!p.startDjSession(tracks, true));
  p.enqueue(tracks.at(4).toMap(), true);
  QCOMPARE(p.queue().first(), tracks.at(1));
  QCOMPARE(p.queue().at(1), tracks.at(4));
  QTRY_COMPARE_WITH_TIMEOUT(p.track().value("id"), "local:1", 5000);
  const auto pair = p.djSessionTransition();
  QCOMPARE(pair.value("from").toMap().value("id"), "local:0");
  QCOMPARE(pair.value("to").toMap().value("id"), "local:1");
  p.rateDjTransition(4);
  QCOMPARE(p.djSessionTransition().value("vote"), 4);
  QTRY_COMPARE(p.m_preparedTrack, tracks.at(4).toMap());
  QTRY_VERIFY(p.m_player->isSeekable());
  p.seek(17);
  QTRY_VERIFY_WITH_TIMEOUT(p.crossfadeActive(), 5000);
  p.seek(1);
  QVERIFY(!p.crossfadeActive() && p.m_dj.pending.isEmpty());
  QCOMPARE(p.djSessionTransition().value("id"), pair.value("id"));
  p.stopDjSession();
  QVERIFY(!p.crossfadeEnabled());
  QCOMPARE(p.track().value("id"), "local:1");
}
