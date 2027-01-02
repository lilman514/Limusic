// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "playback/dj_audition_score.h"
#include <QSet>

void PlaybackRecoveryTest::djBeatOrder() {
  const auto pair = [](int from, int to) { return QJsonArray{from, to, 124.5, 16, true}; };
  const auto verify = [](const djbeat::Result &result, int size, int count, const QJsonArray &pairs) {
    QCOMPARE(result.order.size(), count);
    QCOMPARE(result.order.first(), 0);
    QSet<int> seen;
    int matches = 0;
    for (int i = 0; i < count; ++i) {
      const int track = result.order.at(i);
      QVERIFY(track >= 0 && track < size);
      QVERIFY(!seen.contains(track));
      seen.insert(track);
      if (!i) continue;
      for (const auto &row : pairs) {
        const auto edge = row.toArray();
        if (edge.at(0).toInt() == result.order.at(i - 1) && edge.at(1).toInt() == track) {
          ++matches;
          break;
        }
      }
    }
    QCOMPARE(result.matches, matches);
  };

  QVERIFY(djbeat::select(0, {}, 10).order.isEmpty());
  QVERIFY(djbeat::select(4, {}, 0).order.isEmpty());
  QCOMPARE(djbeat::select(4, {}, 3).order, QList<int>({0, 1, 2}));
  QCOMPARE(djbeat::select(4, {}, 3, 2).order, QList<int>({2, 0, 1}));
  QCOMPARE(djbeat::select(4, {pair(2, 3), pair(3, 1)}, 4, 2).order, QList<int>({2, 3, 1, 0}));
  const QJsonArray invalid{42, QJsonArray{0, 2}, pair(-1, 2), pair(4, 1), pair(0, 4),
                           pair(1, 0), pair(2, 2), QJsonArray{0, 2.5, 120, 8, true},
                           QJsonArray{0, 3, 0, 16, true}, QJsonArray{0, 2, 120, -1, false},
                           QJsonArray{0, 3, 120, 8, 1}};
  const auto plain = djbeat::select(4, invalid, 10);
  QCOMPARE(plain.order, QList<int>({0, 1, 2, 3}));
  QCOMPARE(plain.matches, 0);

  // Taking the first available edge strands two songs.
  const QJsonArray directed{pair(0, 1), pair(0, 3), pair(3, 2), pair(2, 1), pair(0, 3),
                            QJsonArray{1, 4, 127, 8, false}};
  const auto route = djbeat::select(5, directed, 5);
  QCOMPARE(route.order, QList<int>({0, 3, 2, 1, 4}));
  QCOMPARE(route.matches, 4);
  verify(route, 5, 5, directed);
  QCOMPARE(djbeat::select(5, directed, 1).order, QList<int>({0}));
  QCOMPARE(djbeat::select(5, QJsonArray{pair(0, 3), pair(0, 1)}, 2).order, QList<int>({0, 1}));

  // Both routes have four matches. The first transition takes priority.
  const QJsonArray pinned{pair(0, 5), pair(1, 2), pair(2, 3), pair(3, 4), pair(4, 5)};
  const auto first = djbeat::select(6, pinned, 6);
  QCOMPARE(first.order, QList<int>({0, 5, 1, 2, 3, 4}));
  QCOMPARE(first.matches, 4);

  const QJsonArray cycles{pair(0, 5), pair(5, 6), pair(6, 4), pair(4, 5),
                          pair(1, 3), pair(3, 2), pair(2, 1)};
  const auto subset = djbeat::select(8, cycles, 4);
  QCOMPARE(subset.order, QList<int>({0, 5, 6, 4}));
  QCOMPARE(subset.matches, 3);
  const auto full = djbeat::select(8, cycles, 8);
  verify(full, 8, 8, cycles);
  QCOMPARE(full.matches, 5);

  QJsonArray pool{pair(0, 1), pair(0, 71)};
  for (int i = 71; i > 33; --i) pool.append(pair(i, i - 1));
  const auto picks = djbeat::select(72, pool, 40);
  verify(picks, 72, 40, pool);
  QCOMPARE(picks.matches, 39);
  QCOMPARE(picks.order.last(), 33);

  const QJsonArray regularEntry{0, 1, 128, 8, true, 9, 13, .5}, groove{0, 2, 128, 16, true, 9, 13, .5, true};
  QCOMPARE(djbeat::chain({0, 1}, {regularEntry, groove}, {}, 1).order, QList<int>{1});
  const QJsonArray earlier{0, 1, 128, 8, true, 16, 20, .5};
  QCOMPARE(djbeat::chain({1, 0}, {earlier, groove}, {}, 1).order, QList<int>{0});
  QVERIFY(!djbeat::viable({0, 2, 128, 16, true, 9, 13, .9, "yes"}, {}, 2));
  const QJsonArray soft{0, 1, 160, 12, true, 12, 15, .7, false, .18};
  const QJsonArray strong{0, 2, 160, 12, true, 9, 12, .7, false, .94};
  QCOMPARE(djbeat::chain({0, 1}, {soft, strong}, {}, 1).order, QList<int>{1});
  QVERIFY(!djbeat::viable({0, 1, 160, 12, true, 9, 12, .7, false, 1.1}, {}, 2));
  QJsonArray compact{0, 1, 140, 16, true, 12, 16, .73, true, .80, .23};
  QJsonArray layered{0, 2, 140, 16, true, 11, 15, .73, true, .80, .76};
  const QJsonArray onward{1, 3, 140, 16, true, 13, 17, .75, true, .80, .68};
  QCOMPARE(djbeat::chain({0, 1, 2}, {compact, layered, onward}, {}, 2).order, QList<int>{1});
  QJsonObject quick{{"earlyBeatmatch", true}, {"outgoingStart", 120.}, {"targetBpm", 140.},
                    {"energyFit", .84}, {"levelError", .1}, {"bassError", .08}};
  auto deep = QJsonObject{{"earlyBeatmatch", true}, {"outgoingStart", 120.}, {"targetBpm", 140.},
               {"energyFit", .84}, {"stemMix", true}, {"separator", "umxhq"}, {"stemMs", 1250},
               {"mixMethod", "live_remix"}, {"lockedRun", 5.}, {"lockedOverlap", 5.},
               {"stemAffinity", .85}, {"drumsAt", 1.}, {"musicAt", 5.}, {"sharedBeats", 11}};
  QVERIFY(djbeat::auditionReply({{"error", "Loop energy mismatch"}}));
  QVERIFY(djbeat::auditionReply({{"bytes", 0}}));
  QVERIFY(!djbeat::auditionReply({{"bytes", 4096}, {"error", "unexpected payload"}}));
  QVERIFY(!djbeat::auditionReply({}));
  const auto verifiedRemix = djbeat::evidence(quick, deep);
  auto alternate = quick;
  alternate.insert("cuePass", 2);
  const auto loopRequest = djbeat::auditionRequest({{"assessmentOnly", true}}, alternate, 3);
  QCOMPARE(loopRequest["bestCuePass"].toInt(), 2);
  QCOMPARE(loopRequest["loopBars"].toInt(), 4);
  QVERIFY(loopRequest["assessmentOnly"].toBool());
  QVERIFY(!djbeat::auditionRequest({{"avoidStemExchange", true}}, alternate, 3).contains("loopBars"));
  QVERIFY(!djbeat::auditionRequest({}, alternate, 4).contains("loopBars"));
  QVERIFY(verifiedRemix > .8);
  auto uncertain = deep;
  uncertain.remove("drumsAt");
  uncertain.remove("musicAt");
  uncertain.insert("stemAffinity", 0.);
  uncertain.insert("lockedRun", 1.72);
  QVERIFY(djbeat::evidence(quick, uncertain) < .70);
  auto carry = deep;
  carry.remove("drumsAt");
  carry.remove("musicAt");
  carry["mixMethod"] = "vocal_carry";
  const auto supported = djbeat::evidence(quick, carry);
  QVERIFY(supported > .5 && supported < verifiedRemix);
  deep.insert("mixVeto", true);
  QVERIFY(djbeat::evidence(quick, deep) < .5);
  deep.insert("mixVeto", false);
  deep.insert("lockedRun", .3);
  const auto shortMix = djbeat::evidence(quick, deep);
  QVERIFY(shortMix < .5);
  deep.remove("stemMs");
  QVERIFY(djbeat::evidence(quick, deep) < 0.);
  const auto baseline = djbeat::quality(layered);
  compact.append(verifiedRemix);
  layered.append(shortMix);
  QCOMPARE(djbeat::quality(layered), baseline);
  QCOMPARE(djbeat::chain({0, 1}, {compact, layered}, {}, 1).order, QList<int>{0});
  for (int i : {9, 10, 11}) {
    auto malformed = compact;
    malformed[i] = 1.01;
    QVERIFY(!djbeat::viable(malformed, {}, 2));
    malformed[i] = "1";
    QVERIFY(!djbeat::viable(malformed, {}, 2));
  }
  compact[5] = 1.;
  QCOMPARE(djbeat::chain({0, 1}, {compact, layered}, {}, 1).order, QList<int>{1});
  const QList<int> base{2, 1, 3, 0};
  QVERIFY(djbeat::chain(base, {}, {}, 4).order.isEmpty());
  const auto early = [](int a, int b, double left = 10.) {
    return QJsonArray{a, b, 123., 8, true, left, left + 4.};
  };
  const auto verified = djbeat::chain(base, {early(0, 1), early(1, 2), early(4, 3), early(2, 1)}, {}, 4);
  QCOMPARE(verified.order, QList<int>({0, 1}));
  QCOMPARE(verified.matches, 2);
  QCOMPARE(djbeat::chain(base, {early(0, 3, 4), early(0, 1, 14)}, {}, 1).order, QList<int>({0}));
  const QJsonArray clocks{QJsonArray{120, 122, .8, .8}, QJsonArray{122, 0, .8, 0},
                          QJsonArray{121, 124, .8, .6}, QJsonArray{122, 124, .8, .7}};
  const QJsonArray exits{early(0, 1, 17), early(0, 2, 13), early(0, 3, 7)};
  QCOMPARE(djbeat::chain(base, exits, clocks, 1).order, QList<int>({2}));
  QVERIFY(djbeat::chain(base, {early(0, 1, 2), early(1, 2), pair(0, 3)}, {}, 4).order.isEmpty());

  // A lower forecast can win after the mixer verifies a sustained arrangement.
  const QList<int> ranked{0, 1, 2};
  const QJsonArray forecast{0, 1, 140, 16, true, 14, 20, .95, true, .94, .97};
  QJsonArray proven{2, 3, 140, 16, true, 9, 16, .5, false, .65, .4, .70};
  QVERIFY(djbeat::openingQuality(forecast, 3) > djbeat::openingQuality(proven, 3));
  QCOMPARE(djbeat::opening(ranked, {forecast, proven}, {}, 6, {0, 2}).order, QList<int>({2, 3}));
  QCOMPARE(djbeat::opening(ranked, {forecast, proven}, {}, 6, {0}).order, QList<int>({0, 1}));
  proven[0] = 0;
  QCOMPARE(djbeat::chain(ranked, {forecast, proven}, {}, 1).order, QList<int>{2});
  proven[11] = .69;
  QCOMPARE(djbeat::chain(ranked, {forecast, proven}, {}, 1).order, QList<int>{0});
  proven[11] = .95;
  proven[5] = 2.;
  QCOMPARE(djbeat::chain(ranked, {forecast, proven}, {}, 1).order, QList<int>{0});

  // Look ahead without promising the extra song or revisiting an opener.
  const QJsonArray fork{early(0, 1), early(0, 2), early(2, 3)};
  QCOMPARE(djbeat::chain(ranked, fork, {}, 1).order, QList<int>{1});
  QCOMPARE(djbeat::opening(ranked, fork, {}, 2, {0}).order, QList<int>({0, 2, 3}));
  const QJsonArray loop{early(1, 2), early(2, 1), early(2, 3)};
  QCOMPARE(djbeat::opening(ranked, loop, {}, 6, {1}).order, QList<int>({1, 2, 3}));
  QVERIFY(djbeat::opening(ranked, loop, {}, 6, {0}).order.isEmpty());
  QJsonArray connected;
  for (int i = 0; i < 7; ++i) connected.append(early(i, i + 1));
  const QList<int> seven{0, 1, 2, 3, 4, 5, 6};
  const auto opening = djbeat::opening(seven, connected, {}, 6, {0});
  QCOMPARE(opening.matches, 6);
  QCOMPARE(opening.order, seven);
  QCOMPARE(djbeat::opening(seven, connected, {}, 2, {0}).order, QList<int>({0, 1, 2}));
  QVERIFY(djbeat::opening(seven, connected, {}, 0, {0}).order.isEmpty());

  // Playlist sorting must never filter a missing track or collapse a duplicate.
  const QStringList playlist{"playing", "A", "B", "missing", "A", "D"};
  const QJsonArray measured{0, 1, 2, 4, 5};
  const QJsonArray routes{early(0, 2), early(2, 1), early(1, 4), early(5, 4), early(0, 3)};
  const auto sorted = djbeat::reorder(playlist, routes, {}, measured);
  QCOMPARE(sorted.order, QList<int>({1, 0, 2, 4, 3}));
  QCOMPARE(sorted.matches, 3);
  QCOMPARE(djbeat::reorder(playlist, {}, {}, measured).order, QList<int>({0, 1, 2, 3, 4}));
  QCOMPARE(djbeat::reorder(playlist, {early(1, 4)}, {}, measured).matches, 0);
  const QStringList songs{"playing", "one", "two"};
  const QJsonArray all{0, 1, 2};
  QCOMPARE(djbeat::reorder(songs, {soft, strong}, {}, all).order, QList<int>({1, 0}));
  QCOMPARE(djbeat::reorder(songs, {early(0, 2)}, {}, {0, 2}).order, QList<int>({0, 1}));
  QCOMPARE(djbeat::reorder(songs, {early(0, 2, 2), pair(0, 1)}, {}, all).matches, 0);
  // A slightly softer second handoff avoids a much weaker final one.
  const auto withEnergy = [](int from, int to, double fit) {
    return QJsonArray{from, to, 160., 12, true, 10., 14., .7, false, fit};
  };
  const QStringList four{"playing", "A", "B", "C"};
  QJsonArray scored{withEnergy(0, 1, .9), withEnergy(1, 2, .94), withEnergy(2, 3, .35),
                    withEnergy(1, 3, .52), withEnergy(3, 2, .79)};
  const auto reviewed = djbeat::reorder(four, scored, {}, {0, 1, 2, 3});
  QCOMPARE(reviewed.order, QList<int>({0, 2, 1}));
  QCOMPARE(reviewed.matches, 3);
  scored.removeLast();
  QCOMPARE(djbeat::reorder(four, scored, {}, {0, 1, 2, 3}).order, QList<int>({0, 1, 2}));
  scored.append(early(3, 2));
  QCOMPARE(djbeat::reorder(four, scored, {}, {0, 1, 2, 3}).order, QList<int>({0, 1, 2}));
  QStringList many{"currently playing"};
  QJsonArray rows{0}, links;
  for (int i = 1; i <= 50; ++i) {
    many.append(QString::number(i));
    rows.append(i);
    links.append(early(i == 1 ? 0 : 52 - i, 51 - i));
  }
  const auto maximum = djbeat::reorder(many, links, {}, rows);
  QCOMPARE(maximum.matches, 50);
  for (int i = 0; i < 50; ++i) QCOMPARE(maximum.order.at(i), 49 - i);
}
