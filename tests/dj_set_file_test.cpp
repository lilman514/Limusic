// SPDX-License-Identifier: AGPL-3.0-or-later
#include "dj_set_file.h"
#include <QTemporaryDir>
#include <QtTest>

class DjSetFileTest : public QObject {
  Q_OBJECT
  DjSetFile files;
  QTemporaryDir tmp;
  QUrl url() const { return QUrl::fromLocalFile(tmp.filePath("roundtrip.limix")); }
  static QVariantMap track(QString id) {
    return {{"id", id}, {"type", "song"}, {"title", "Evening"}, {"artist", "Rain"},
            {"durationSeconds", 193}, {"thumbnail", "do-not-export"}, {"vote", 1},
            {"streamUrl", "do-not-export"}, {"session", "do-not-export"}};
  }
private slots:
  void roundTrip() {
    const auto a = track("abcdefghij1"), b = track("Z_-45678901");
    const auto result = files.write(url(), "Late set", {a, b, a});
    QCOMPARE(result.value("count").toInt(), 3);
    QFile in(url().toLocalFile());
    QVERIFY(in.open(QIODevice::ReadOnly));
    const auto bytes = in.readAll();
    QVERIFY(!bytes.contains("do-not-export") && !bytes.contains("vote"));
    QVERIFY(bytes.size() < 250);
    const auto parsed = files.read(url());
    QCOMPARE(parsed.value("title").toString(), QString("Late set"));
    const auto songs = parsed.value("tracks").toList();
    QCOMPARE(songs.size(), 3);
    QCOMPARE(songs[0], songs[2]);
    QCOMPARE(songs[1].toMap().value("id"), b.value("id"));
    QCOMPARE(songs[1].toMap().value("artist"), b.value("artist"));
    QCOMPARE(songs[1].toMap().value("durationSeconds").toInt(), 193);
  }
  void largeSet() {
    QVariantList rows;
    for (int j = 0; j < 10000; ++j) {
      auto row = track(QString::number(j).rightJustified(11, '0'));
      row["title"] = QString(240, QChar(0x96ea));
      row["artist"] = QString(180, QChar(0x5c71));
      rows.append(row);
    }
    const auto result = files.write(url(), "Unicode", rows);
    const auto size = result.value("bytes").toInt();
    QVERIFY(size > 0 && size <= 4900000);
    qInfo() << rows.size() << "tracks," << size << "bytes";
    const auto read = files.read(url()).value("tracks").toList();
    QCOMPARE(read.size(), rows.size());
    for (int i = 0; i < read.size(); ++i)
      QCOMPARE(read[i].toMap().value("id"), rows[i].toMap().value("id"));
    rows.append(rows.first());
    QVERIFY(files.write(url(), "Too large", rows).contains("error"));
    QCOMPARE(QFileInfo(url().toLocalFile()).size(), size);
  }
  void badFiles() {
    QVERIFY(files.read(QUrl("https://example.org/test.limix")).contains("error"));
    QVERIFY(files.read(QUrl("file://remote/data.limix")).contains("error"));
    QVERIFY(files.write(url(), "No", {track("../../local")}).contains("error"));
    for (const auto &raw : QList<QByteArray>{
        "{", QByteArray(4900001, ' '),
        "{\"format\":\"limix\",\"version\":2,\"title\":\"X\",\"tracks\":[[\"abcdefghijk\",\"x\",\"\",1]]}",
        "{\"format\":\"limix\",\"version\":1,\"title\":\"X\",\"tracks\":[[\"abcdefghijk\",\"x\",\"\",1],[]]}",
        "{\"format\":\"limix\",\"version\":1,\"title\":\"X\",\"tracks\":[[\"file://host\",\"x\",\"\",1]]}"}) {
      QFile in(url().toLocalFile());
      QVERIFY(in.open(QIODevice::WriteOnly | QIODevice::Truncate));
      QCOMPARE(in.write(raw), raw.size());
      in.close();
      const auto result = files.read(url());
      QVERIFY(result.contains("error") && !result.contains("tracks"));
    }
  }
};
QTEST_GUILESS_MAIN(DjSetFileTest)
#include "dj_set_file_test.moc"
