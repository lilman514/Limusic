// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "playback/adaptive_mix/mix_comparison.h"

void PlaybackRecoveryTest::mixRefinementRanking() {
  using mixcomparison::rejection;
  QJsonObject first{{"outgoingStart", 100}, {"earlyBeatmatch", true}, {"targetBpm", 150},
                    {"energyFit", .82}, {"drumSimilarity", .85}, {"lockedRun", 2.4},
                    {"lockedOverlap", 2.6}, {"sharedBeats", 6}, {"outgoingGap", true},
                    {"outgoingLeadEnd", 108.}, {"incomingGap", true}};
  auto longer = first;
  longer["duration"] = 12;
  QVERIFY(!rejection(first, longer, 1.).isEmpty());
  longer["drumsAt"] = 2.;
  longer["musicAt"] = 8.;
  longer["stemAffinity"] = .83;
  longer["stemMix"] = true;
  longer["separator"] = "umxhq";
  longer["lockedRun"] = 5.6;
  longer["lockedOverlap"] = 6.8;
  longer["sharedBeats"] = 14;
  longer["outgoingStart"] = 94.;
  QVERIFY(rejection(first, longer, 30.).isEmpty());
  auto fission = longer;
  fission["separator"] = "stem-fission-small";
  QVERIFY(mixcomparison::staged(fission));
  QCOMPARE(mixcomparison::merit(fission), mixcomparison::merit(longer));
  fission["separator"] = "dsp";
  QVERIFY(!mixcomparison::staged(fission));
  auto bridge = longer;
  bridge["mixMethod"] = "drum_bridge";
  bridge["mixBeats"] = 12;
  bridge["lockedRun"] = 8.;
  QVERIFY(!rejection(first, bridge, 2.).isEmpty());
  bridge.remove("drumsAt");
  bridge.remove("musicAt");
  bridge["bridgeVerified"] = true;
  QVERIFY(rejection(first, bridge, 2.).isEmpty());
  QVERIFY(!rejection(longer, bridge, 2.).isEmpty());
  bridge["bassError"] = .11;
  QVERIFY(!rejection(first, bridge, 2.).isEmpty());
  auto simple = longer;
  simple["mixMethod"] = "vocal_carry";
  simple.remove("drumsAt");
  simple.remove("musicAt");
  QVERIFY(!rejection(longer, simple, 2.).isEmpty());
  QVERIFY(rejection(simple, longer, 2.).isEmpty());
  auto moreBars = longer;
  moreBars["peakStress"] = .03;
  QVERIFY(rejection(first, moreBars, 30.).isEmpty());
  moreBars["duration"] = 3.2;
  QVERIFY(!rejection(first, moreBars, 30.).isEmpty());
  QVERIFY(!rejection(longer, first, 30.).isEmpty());
  QVERIFY(!rejection(first, longer, 86.).isEmpty());
  QVERIFY(!rejection(longer, longer, 1.).isEmpty());
  const QJsonObject bad{{"energyFit", .43}, {"mixVeto", true}, {"drumSimilarity", .34},
                       {"peakStress", .08}, {"outgoingGap", false}, {"outgoingLeadEnd", 107.},
                       {"earlyBeatmatch", false}, {"bassError", .2}, {"incomingGap", false}};
  for (auto i = bad.begin(); i != bad.end(); ++i) {
    auto worse = longer;
    worse[i.key()] = i.value();
    QVERIFY2(!rejection(first, worse, 2.).isEmpty(), qPrintable(i.key()));
  }

  QJsonObject early{{"strategy", "energy blend"}, {"outgoingStart", 100},
                    {"longestOverlap", 2.}, {"overlapSeconds", 2.}};
  auto freeSwap = early;
  freeSwap["mixMethod"] = "stem_exchange";
  freeSwap["stemMix"] = true;
  freeSwap["separator"] = "umxhq";
  freeSwap["drumsAt"] = 2.;
  freeSwap["musicAt"] = 3.7;
  freeSwap["stemAffinity"] = .80;
  freeSwap["longestOverlap"] = 1.3;
  freeSwap["overlapSeconds"] = 1.3;
  QVERIFY(mixcomparison::merit(freeSwap) > mixcomparison::merit(early));
  QCOMPARE(rejection(early, freeSwap, 2.), QStringLiteral("keep unclocked blend"));

  auto exchange = longer;
  exchange["mixMethod"] = "stem_exchange";
  exchange["mixBeats"] = 16;
  exchange["cuePass"] = 2;
  exchange["incomingCue"] = 8.;
  auto extended = exchange;
  extended["loopBeats"] = 16;
  first["levelError"] = .11;
  first["bassError"] = .08;
  extended["levelError"] = .12;
  extended["bassError"] = .09;
  QVERIFY(rejection(first, extended, 2.).isEmpty());
  for (const auto &loss : {QJsonObject{{"levelError", .16}}, QJsonObject{{"bassError", .13}},
                           QJsonObject{{"lockedRun", 2.}}, QJsonObject{{"sharedBeats", 6}}}) {
    auto rough = extended;
    rough.insert(loss.begin().key(), loss.begin().value());
    QCOMPARE(rejection(first, rough, 2.), QStringLiteral("loop continuity or dynamics"));
  }
  mixcomparison::Auditions alternate;
  alternate.round = 2;
  const auto next = alternate.next({{"avoidStemExchange", true}}, first, 3, 2.);
  QVERIFY(next["avoidStemExchange"].toBool());
  QVERIFY(!next.contains("loopBars"));

  auto phrase = exchange;
  phrase["sectionRank"] = 0;
  phrase["sectionShift"] = -3.2;
  phrase["phraseFit"] = .82;
  phrase["phraseHarmony"] = .68;
  QVERIFY(rejection(exchange, phrase, 2.).isEmpty());
  for (const auto &bad : {QJsonObject{{"phraseFit", .35}}, QJsonObject{{"phraseHarmony", .23}},
                          QJsonObject{{"separator", "none"}}, QJsonObject{{"stemMix", false}}}) {
    auto invalid = phrase;
    invalid["mixScore"] = -3.;
    invalid.insert(bad.begin().key(), bad.begin().value());
    QVERIFY(!rejection(exchange, invalid, 2.).isEmpty());
  }
  mixcomparison::Auditions kept;
  kept.round = 5;
  auto loop = kept.next({}, phrase, 8, 2.);
  QCOMPARE(loop["loopBars"].toInt(), 8);
  QCOMPARE(loop["sectionShift"].toDouble(), -3.2);
  QCOMPARE(loop["sectionRank"].toInt(-1), 0);
  auto polished = exchange;
  polished["timingChecks"] = 14;
  polished["timingGain"] = .85;
  polished["drumsAt"] = 2.04;
  polished["levelError"] = .01;
  QVERIFY(rejection(exchange, polished, 2., true).isEmpty());
  QVERIFY(!rejection(exchange, polished, 2.).isEmpty());
  QVERIFY(!rejection(exchange, polished, -1., true).isEmpty());
  QVERIFY(!rejection(exchange, polished, 86., true).isEmpty());
  const QJsonObject invalid{{"mixMethod", "live_remix"}, {"remixOutgoing", true}, {"vocalShift", 1},
                            {"tradePart", "music"}, {"vocalIn", 2.5}, {"mixBeats", 20}, {"cuePass", 3},
                            {"kitOffsetBeats", 4}, {"musicOffsetBeats", 4}, {"kitCycleBeats", 8},
                            {"sectionShift", 1.6}, {"sectionRank", 2},
                            {"loopBeats", 16}, {"outgoingStart", 94.02}, {"incomingCue", 8.04},
                            {"lockedRun", 5.5}, {"lockedOverlap", 6.6}, {"sharedBeats", 13},
                            {"timingChecks", 0}, {"timingGain", 0.}, {"mixVeto", true}, {"outgoingGap", false},
                            {"levelError", .02}, {"bassError", .02}, {"peakStress", .01}};
  for (auto it = invalid.begin(); it != invalid.end(); ++it) {
    auto worse = polished;
    worse["mixScore"] = -2.;
    worse[it.key()] = it.value();
    QVERIFY2(!rejection(exchange, worse, 2., true).isEmpty(), qPrintable(it.key()));
  }
  for (const auto *method : {"live_remix", "percussion_relay", "stem_exchange"}) {
    auto staged = exchange;
    staged["mixMethod"] = method;
    QVERIFY(mixcomparison::timedExchange(staged));
    staged["targetBpm"] = 0.;
    QVERIFY(!mixcomparison::timedExchange(staged));
  }
  QVERIFY(!mixcomparison::timedExchange(simple));

  mixcomparison::Auditions auditions;
  const QJsonObject base{{"refinePass", 0}, {"position", 0.}, {"style", "dj"}};
  int pass = 0;
  for (int round = 1; round <= 12; ++round) {
    auto request = auditions.next(base, first, ++pass, round);
    QCOMPARE(request.value("auditionRound").toInt(), round);
    QCOMPARE(request.value("refinePass").toInt(), pass);
    QVERIFY(!request.contains("stemTiming"));
    const int bars = round % 3 ? 0 : round == 6 ? 8 : round == 9 ? 16 : 4;
    QCOMPARE(request.value("loopBars").toInt(), bars);
    auto winner = exchange;
    if (bars) {
      winner["loopBeats"] = 4*bars;
      winner["mixBeats"] = 4*bars;
    }
    auditions.accepted(winner);
    QVERIFY(auditions.pending);
    auto recheck = auditions.next(base, winner, ++pass, round + .5);
    QCOMPARE(recheck.take("refinePass").toInt(), pass);
    QCOMPARE(recheck.take("position").toDouble(), round + .5);
    const auto gates = recheck.take("stemTiming").toObject();
    QCOMPARE(gates.value("drumsAt"), winner.value("drumsAt"));
    QCOMPARE(gates.value("musicAt"), winner.value("musicAt"));
    request.remove("refinePass");
    request.remove("position");
    QCOMPARE(recheck, request);
    if (round % 2) auditions.accepted(winner);
    QVERIFY(!auditions.pending);
  }
  auditions.next(base, first, ++pass, 81.);
  auditions.accepted(exchange);
  QVERIFY(!auditions.next(base, exchange, ++pass, 82.).contains("stemTiming"));
  QCOMPARE(auditions.round, 14);
}

void PlaybackRecoveryTest::mixRefinementLifecycle() {
  QTemporaryDir media;
  AdaptiveMixController mix;
  if (!mix.available()) QSKIP("DJ mixer unavailable");
  mix.setDjMode(true);
  const auto tracks = queueAudioFiles(media, 60);
  writeTestPulses(tracks);
  double position = -1.;
  mix.setPlaybackPosition([&] { return position; });
  const auto start = [&](int index) {
    auto a = tracks.first().toMap(), b = tracks.at(index).toMap();
    const auto url = [](const QVariantMap &t) { return QUrl::fromLocalFile(t.value("localPath").toString()); };
    mix.prepare(QString::number(index), url(a), url(b), 60., 1., a, b, 6, false);
  };
  start(1);
  QTRY_VERIFY_WITH_TIMEOUT(mix.refining(), 12000);
  QVERIFY(mix.ready() && !mix.preparing() && !mix.locked());
  QTest::qWait(230);
  QCOMPARE(mix.refinementPass(), 0);
  position = 1.;
  mix.lockPlan();
  const auto ready = mix.pcm();
  const auto original = mix.mixDiagram();
  QTest::qWait(260);
  QVERIFY(!mix.refining() && mix.locked() && mix.ready());
  QVERIFY(mix.pcm() == ready && mix.mixDiagram() == original);
  start(2);
  QTRY_VERIFY_WITH_TIMEOUT(mix.refining(), 12000);
  QVERIFY(!mix.locked());
  mix.guardCue(mix.outgoingStart() - 1.);
  QVERIFY(mix.ready() && mix.locked() && !mix.refining());
  start(3);
  QTRY_VERIFY_WITH_TIMEOUT(mix.refining(), 12000);
  QTest::qWait(180);
  start(4);
  QTRY_VERIFY_WITH_TIMEOUT(mix.refining(), 12000);
  QCOMPARE(mix.pair(), "4");
  int rounds = 0;
  bool lost = false;
  connect(&mix, &AdaptiveMixController::changed, &mix, [&] {
    ++rounds;
    if (!mix.ready() || mix.preparing() || mix.pair() != "4") lost = true;
  });
  QTRY_VERIFY_WITH_TIMEOUT(rounds >= 7, 35000);
  QVERIFY(mix.refining() && !mix.locked());
  position = mix.outgoingStart() - 7.;
  mix.guardCue(position);
  QVERIFY(mix.locked() && !mix.refining());
  QVERIFY(!lost && mix.ready() && !mix.pcm().isEmpty());
}
