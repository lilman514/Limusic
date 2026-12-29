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
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE. See the GNU Affero General Public License for more
 * details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with Orchard. If not, see <https://www.gnu.org/licenses/>.
 */

#include "playback/music_video_controller.h"
#include "playback/music_video_match.h"
#include "playback/soundtrack_match.h"
#include <QtEndian>
#include <cmath>
#include "auth/auth_manager.h"
#include "playback/playback_controller.h"
#include "scripted_youtube_provider.h"
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace {

QJsonObject video(const QString &id, const QString &title, const QString &artist, int seconds,
                  const QString &type = QStringLiteral("MUSIC_VIDEO_TYPE_OMV"), bool isExplicit = false) {
  return QJsonObject{{QStringLiteral("id"), id},
                     {QStringLiteral("title"), title},
                     {QStringLiteral("artist"), artist},
                     {QStringLiteral("durationSeconds"), seconds},
                     {QStringLiteral("musicVideoType"), type},
                     {QStringLiteral("explicit"), isExplicit}};
}

QVariantMap song(int seconds = 243) {
  return QVariantMap{{QStringLiteral("id"), QStringLiteral("songAudio01")},
                     {QStringLiteral("type"), QStringLiteral("song")},
                     {QStringLiteral("title"), QStringLiteral("Midnight City")},
                     {QStringLiteral("artist"), QStringLiteral("M83")},
                     {QStringLiteral("durationSeconds"), seconds}};
}

} // namespace

class MusicVideoMatchTest : public QObject {
  Q_OBJECT

  QTemporaryDir settings;

  static int lastRequest(const QString &method) {
    for (int i = invocations.size(); i > 0; --i)
      if (invocations[i - 1].method == method)
        return i;
    return 0;
  }

private slots:
  void initTestCase() {
    QVERIFY(settings.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("OrchardTest");
    QCoreApplication::setApplicationName("VideoChoice");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QSettings().setValue("playback/persistenceEnabled", false);
    QSettings().setValue("playback/autoplayEnabled", false);
  }

  void matchesEditedSoundtracks() {
    // A changing melody and drum accents, with quieter audio and a cut in the video.
    auto notes = [](int seconds, int seed, double gain) {
      QByteArray pcm(seconds * 16000, Qt::Uninitialized);
      double phase = 0;
      for (int i = 0; i < seconds * 8000; ++i) {
        const int note = i / 1389 + seed;
        const auto pitch = (quint32(note) * 2654435761u) ^ (quint32(note * note) * 2246822519u);
        phase += 0.09 + 0.05 * ((pitch >> 16) % 37);
        const double beat = std::exp(-double(i % 3850) / 820);
        const double level = 0.2 + 0.8 * (pitch % 101) / 100;
        const double sample = level * (16000 * beat * std::sin(phase) + 5200 * std::sin(phase / 7));
        qToLittleEndian<qint16>(qint16(gain * sample), pcm.data() + 2 * i);
      }
      return pcm;
    };
    const auto song = soundtrack::analyze(notes(32, 0, 1));
    const auto quieter = notes(32, 0, 0.4);
    const QByteArray dialogue = notes(7, 17, 0.9);
    const QByteArray intro(16000 * 5 + 224, 0);
    const auto edit = soundtrack::analyze(intro + quieter.left(16 * 16000) + dialogue + quieter.mid(16 * 16000));
    const auto before = soundtrack::locate(song, edit, 8.0);
    const auto after = soundtrack::locate(song, edit, 24.0);
    QVERIFY(std::abs(before.position - 13.014) < 0.05);
    QVERIFY(std::abs(after.position - 36.014) < 0.05);
    QVERIFY(std::abs(soundtrack::locate(edit, song, 36.014).position - 24.0) < 0.05);
    const auto repeat = soundtrack::analyze(intro + quieter + quieter);
    QVERIFY(std::abs(soundtrack::locate(song, repeat, 8.0).position - 13.014) < 0.05);
    const auto other = soundtrack::analyze(notes(12, 2000, 1.0));
    QCOMPARE(soundtrack::locate(song, other, 8).confidence, 0.0);
    const auto silent = soundtrack::analyze(QByteArray(16000 * 10, 0));
    QCOMPARE(soundtrack::locate(song, silent, 8).position, 8.0);
    QCOMPARE(soundtrack::locate(silent, song, 8).confidence, 0.0);
    QCOMPARE(soundtrack::locate(song, edit, 33).confidence, 0.0);
  }

  void videoChoiceIsPerSong() {
    YouTubeProvider provider;
    AuthManager auth(&provider, true);
    PlaybackController playback(&provider, &auth, nullptr);
    MusicVideoController player(&provider, &auth, &playback);
    QVERIFY(auth.setSession("SAPISID=fixture; SID=fixture"));
    provider.resultReady(0, QJsonObject{{"name", "Fixture"}});
    const QVariantMap row{{"id", "videoItem01"}, {"type", "video"}};
    player.playVideo(row);
    QVERIFY(player.theater());
    const auto first = lastRequest("playback.resolveVideo");
    QVERIFY(first);
    player.setMini(true);

    playback.playSong(song());
    QVERIFY(!player.isOpen() && !player.mini() && !player.available());
    player.show();
    QVERIFY(!player.isOpen());
    const auto search = lastRequest("catalog.search");
    QVERIFY(search > first);
    provider.resultReady(first, QJsonObject{});
    QCOMPARE(player.status(), "checking");
    const QJsonArray items{video("matchedId01", "Midnight City", "M83", 243)};
    const QJsonObject section{{"key", "videos"}, {"items", items}};
    provider.resultReady(search, QJsonObject{{"sections", QJsonArray{section}}});
    QVERIFY(player.available() && !player.isOpen());
    QCOMPARE(lastRequest("playback.resolveVideo"), first);

    player.show();
    QVERIFY(player.theater());
    const auto watch = lastRequest("playback.resolveVideo");
    QVERIFY(watch > search);
    player.hide();
    provider.resultReady(watch, QJsonObject{});
    QVERIFY(!player.isOpen() && player.available());
    player.show();
    provider.requestFailed(lastRequest("playback.resolveVideo"), "Unavailable");
    QVERIFY(!player.isOpen() && !player.available());

    player.playVideo(row);
    QVERIFY(player.theater());
    provider.requestFailed(lastRequest("playback.resolveVideo"), "[YT_UNAVAILABLE] Video unavailable");
    QCOMPARE(player.status(), "unavailable");
    QVERIFY(!player.isOpen() && !player.available());
    QCOMPARE(playback.shownTrack().value("id").toString(), row.value("id").toString());
    QVERIFY(!provider.unavailable(row));
    player.playVideo(row);
    QVERIFY(!player.isOpen() && !player.available());
    playback.playSong({{"id", "noVideoHere"}, {"type", "song"}});
    QVERIFY(!player.isOpen());
    provider.resultReady(lastRequest("catalog.search"), QJsonObject{});
    QVERIFY(!player.available());
    playback.playSong(song());
    QVERIFY(player.available() && !player.isOpen());
    playback.playSong({{"id", "noVideoHere"}, {"type", "song"}});
    QVERIFY(!player.isOpen() && !player.available());
  }

  void movingTheMiniPlayerDoesNotRebindTheVideoSource() {
    const auto &meta = MusicVideoController::staticMetaObject;
    const auto source = meta.property(meta.indexOfProperty("source"));
    QVERIFY(source.hasNotifySignal());
    for (const auto *name : {"mini", "miniCorner"}) {
      const auto layout = meta.property(meta.indexOfProperty(name));
      QVERIFY(layout.hasNotifySignal());
      QVERIFY(layout.notifySignalIndex() != source.notifySignalIndex());
    }
  }

  void stripsVideoDecorations() {
    QCOMPARE(musicvideo::normalizedTitle(QStringLiteral("Midnight City (Official Video)")),
             QStringLiteral("midnight city"));
    QCOMPARE(musicvideo::normalizedTitle(QStringLiteral("Midnight City [4K Remaster]")),
             QStringLiteral("midnight city"));
    // Version tags that are not video decorations stay part of the title.
    QCOMPARE(musicvideo::normalizedTitle(QStringLiteral("Midnight City (Live)")),
             QStringLiteral("midnight city live"));
  }

  void videoRowsAreTheirOwnVideo() {
    QVariantMap row = song();
    row.insert(QStringLiteral("musicVideoType"), QStringLiteral("MUSIC_VIDEO_TYPE_OMV"));
    QCOMPARE(musicvideo::directVideoId(row), QStringLiteral("songAudio01"));
    QVERIFY(musicvideo::directVideoId(song()).isEmpty());
  }

  void readsVideoSection() {
    const QJsonObject result{{QStringLiteral("sections"), QJsonArray{
        QJsonObject{{QStringLiteral("key"), QStringLiteral("songs")}, {QStringLiteral("items"), QJsonArray{}}},
        QJsonObject{{QStringLiteral("key"), QStringLiteral("videos")},
                    {QStringLiteral("items"), QJsonArray{video(QStringLiteral("a"), QStringLiteral("x"), QStringLiteral("y"), 1)}}}}}};
    QCOMPARE(musicvideo::videoCandidates(result).size(), 1);
  }

  void prefersOfficialSameArtist() {
    const QJsonArray candidates{
        video(QStringLiteral("cover"), QStringLiteral("Midnight City"), QStringLiteral("Someone Else"), 243,
              QStringLiteral("MUSIC_VIDEO_TYPE_UGC")),
        video(QStringLiteral("official"), QStringLiteral("Midnight City (Official Video)"), QStringLiteral("M83"), 245)};
    QCOMPARE(musicvideo::bestVideoId(song(), candidates), QStringLiteral("official"));
  }

  void acceptsIntrosAndOutros() {
    const QJsonArray candidates{
        video(QStringLiteral("intro"), QStringLiteral("Midnight City"), QStringLiteral("M83"), 290)};
    QCOMPARE(musicvideo::bestVideoId(song(), candidates), QStringLiteral("intro"));
    // Without a song runtime there is nothing to compare against.
    QCOMPARE(musicvideo::bestVideoId(song(0), candidates), QStringLiteral("intro"));
  }

  void rejectsAnotherRuntime() {
    const QJsonArray candidates{
        video(QStringLiteral("extended"), QStringLiteral("Midnight City"), QStringLiteral("M83"), 420)};
    QVERIFY(musicvideo::bestVideoId(song(), candidates).isEmpty());
  }

  void prefersCloserRuntime() {
    const QJsonArray candidates{
        video(QStringLiteral("long"), QStringLiteral("Midnight City"), QStringLiteral("M83"), 300),
        video(QStringLiteral("close"), QStringLiteral("Midnight City"), QStringLiteral("M83"), 246)};
    QCOMPARE(musicvideo::bestVideoId(song(), candidates), QStringLiteral("close"));
  }

  void keepsExplicitBoundary() {
    const QJsonArray candidates{
        video(QStringLiteral("dirty"), QStringLiteral("Midnight City"), QStringLiteral("M83"), 243,
              QStringLiteral("MUSIC_VIDEO_TYPE_OMV"), true)};
    QVERIFY(musicvideo::bestVideoId(song(), candidates).isEmpty());
  }

  void ignoresAudioOnlyRows() {
    const QJsonArray candidates{
        video(QStringLiteral("atv"), QStringLiteral("Midnight City"), QStringLiteral("M83"), 243,
              QStringLiteral("MUSIC_VIDEO_TYPE_ATV"))};
    QVERIFY(musicvideo::bestVideoId(song(), candidates).isEmpty());
  }
};

QTEST_MAIN(MusicVideoMatchTest)
#include "music_video_match_test.moc"
