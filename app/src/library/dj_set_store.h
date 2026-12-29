// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>
#include <QUuid>
#include <QVariantList>

namespace djSets {
constexpr int maxTracks = 10000;
constexpr int maxLine = 16384;

inline QString filePath(const QString &directory, const QString &id) {
  const QUuid uuid(id);
  if (directory.isEmpty() || uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != id)
    return {};
  return QDir(directory).filePath(id + ".jsonl");
}

inline QString thumbnail(const QString &value) {
  const QUrl url(value);
  const QString host = url.host();
  if (!url.isValid() || url.scheme() != "https" || !url.userInfo().isEmpty() ||
      url.port() != -1 || value.size() > 1024 ||
      !(host.endsWith(".ytimg.com") || host.endsWith(".googleusercontent.com") ||
        host.endsWith(".ggpht.com"))) return {};
  return url.toString(QUrl::RemoveQuery | QUrl::RemoveFragment);
}

// Accept only streaming identities and display metadata. Live playback rows can
// also contain signed URLs, account-specific playlist keys and nested objects.
inline QVariantMap metadata(const QVariantMap &source) {
  static const QRegularExpression videoId(QStringLiteral("\\A[A-Za-z0-9_-]{11}\\z"));
  const auto id = source.value("id").toString();
  if (!videoId.match(id).hasMatch()) return {};
  const auto type = source.value("type").toString();
  const auto title = source.value("title").toString().trimmed().left(300);
  QVariantMap row{{"id", id}, {"type", type == "video" || type == "track" ? type : QStringLiteral("song")},
                  {"title", title.isEmpty() ? id : title}};
  for (const auto key : {"artist", "album", "mixGenre"}) {
    const auto text = source.value(key).toString().trimmed().left(256);
    if (!text.isEmpty()) row.insert(key, text);
  }
  const auto art = thumbnail(source.value("thumbnail").toString());
  if (!art.isEmpty()) row.insert("thumbnail", art);
  const double seconds = source.value("durationSeconds", source.value("duration")).toDouble();
  if (seconds > 0 && seconds <= 86400) {
    const int n = qRound(seconds);
    row.insert("durationSeconds", n);
    row.insert("duration", QStringLiteral("%1:%2").arg(n / 60).arg(n % 60, 2, 10, QChar('0')));
  }
  const auto kind = source.value("musicVideoType").toString();
  if (kind.startsWith("MUSIC_VIDEO_TYPE_") && kind.size() < 64) row.insert("musicVideoType", kind);
  if (source.contains("isAudioOnly")) row.insert("isAudioOnly", source.value("isAudioOnly").toBool());
  const auto origin = source.value("djSource").toString();
  if (origin == "liked" || origin == "playlist" || origin == "suggestion") {
    row.insert("djSource", origin);
    row.insert("djLiked", origin == "liked" || source.value("djLiked").toBool());
    row.insert("suggestion", origin == "suggestion");
  }
  return row;
}

inline QVariantMap readLine(QFile &file) {
  const auto bytes = file.readLine(maxLine);
  if (!bytes.endsWith('\n')) return {};
  return QJsonDocument::fromJson(bytes).object().toVariantMap();
}

inline QVariantMap readSummary(QFile &file, const QString &id) {
  if (file.fileName().isEmpty() || QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly)) return {};
  const auto header = readLine(file);
  const int count = header.value("count").toInt();
  const auto title = header.value("title").toString().trimmed();
  if (header.value("id").toString() != id || count < 1 || count > maxTracks ||
      title.isEmpty() || title.size() > 150) return {};
  return {{"id", id}, {"title", title}, {"count", count},
          {"thumbnail", thumbnail(header.value("thumbnail").toString())}};
}

// The first JSON line is enough to populate the shelf even for long sets.
inline QVariantList list(const QString &directory) {
  QVariantList result;
  if (directory.isEmpty()) return result;
  const auto entries = QDir(directory).entryInfoList({"*.jsonl"}, QDir::Files | QDir::NoSymLinks, QDir::Time);
  for (const auto &entry : entries) {
    const QString id = entry.completeBaseName();
    QFile file(filePath(directory, id));
    const auto summary = readSummary(file, id);
    if (!summary.isEmpty()) result.append(summary);
  }
  return result;
}

inline QVariantList tracks(const QString &directory, const QString &id) {
  QFile file(filePath(directory, id));
  const int count = readSummary(file, id).value("count").toInt();
  if (!count) return {};
  QVariantList result;
  result.reserve(count);
  for (int i = 0; i < count; ++i) {
    const auto row = metadata(readLine(file));
    if (row.isEmpty()) return {};
    result.append(row);
  }
  return result;
}

inline QVariantMap save(const QString &directory, const QString &title, const QVariantList &rows) {
  const auto name = title.trimmed();
  if (directory.isEmpty() || name.isEmpty() || name.size() > 150 || rows.isEmpty() ||
      rows.size() > maxTracks || !QDir().mkpath(directory)) return {};
  const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
  QSaveFile file(filePath(directory, id));
  if (!file.open(QIODevice::WriteOnly)) return {};
  const auto write = [&file](const QVariantMap &row) {
    const auto line = QJsonDocument(QJsonObject::fromVariantMap(row)).toJson(QJsonDocument::Compact) + '\n';
    return line.size() < maxLine && file.write(line) == line.size();
  };
  const QVariantMap summary{{"id", id}, {"title", name}, {"count", int(rows.size())},
                            {"thumbnail", thumbnail(rows.first().toMap().value("thumbnail").toString())}};
  if (!write(summary)) return {};
  for (const auto &value : rows) {
    const auto row = metadata(value.toMap());
    if (row.isEmpty() || !write(row)) return {};
  }
  return file.commit() ? summary : QVariantMap{};
}

inline bool remove(const QString &directory, const QString &id) {
  const auto path = filePath(directory, id);
  return !path.isEmpty() && !QFileInfo(path).isSymLink() && QFile::remove(path);
}
} // namespace djSets
