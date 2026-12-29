// SPDX-License-Identifier: AGPL-3.0-or-later
#include "dj_set_file.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

namespace {
constexpr int maxTracks = 10000;
constexpr int maxBytes = 4'900'000;

QVariantMap error(const QString &message) {
  return {{"error", message}};
}

QString setPath(const QUrl &file) {
  const QString path = file.toLocalFile();
  if (!file.isLocalFile() || !file.host().isEmpty() || !QDir::isAbsolutePath(path)
      || file.hasQuery() || file.hasFragment() || path.startsWith("//")
      || !path.endsWith(".limix", Qt::CaseInsensitive)) return {};
  const QFileInfo info(path);
  if (info.isSymLink() || (info.exists() && !info.isFile())) return {};
  return path;
}

bool videoId(const QString &id) {
  static const QRegularExpression valid(QStringLiteral("\\A[A-Za-z0-9_-]{11}\\z"));
  return valid.match(id).hasMatch();
}

// Share display text only. Imported labels also appear in UI that supports rich text.
QString label(QString text, int limit) {
  static const QRegularExpression formatting(QStringLiteral("[\\p{Cc}\\p{Cs}<>\\x{202A}-\\x{202E}\\x{2066}-\\x{2069}]"));
  text = text.left(limit).remove(formatting).trimmed();
  if (!text.isEmpty() && text.back().isHighSurrogate()) text.chop(1);
  return text;
}

// Only shorten labels if the whole set would otherwise exceed the file budget.
QString fit(QString text, int budget) {
  while (text.toUtf8().size() + text.count('"') + text.count('\\') > budget) {
    text.chop(1);
    if (!text.isEmpty() && text.back().isHighSurrogate()) text.chop(1);
  }
  return text;
}

QByteArray encode(const QString &title, const QJsonArray &rows) {
  return QJsonDocument(QJsonObject{{"format", "limix"}, {"version", 1},
                                   {"title", title}, {"tracks", rows}}).toJson(QJsonDocument::Compact);
}
}

QVariantMap DjSetFile::write(const QUrl &file, const QString &name, const QVariantList &tracks) const {
  const auto path = setPath(file);
  const auto title = label(name, 150);
  if (path.isEmpty()) return error(tr("Choose a local .limix file."));
  if (title.isEmpty() || tracks.isEmpty() || tracks.size() > maxTracks)
    return error(tr("Choose a named set with 1 to 10,000 songs."));
  QJsonArray rows;
  for (const auto &track : tracks) {
    const auto song = track.toMap();
    const QString id = song.value("id").toString();
    if (!videoId(id)) return error(tr("Only YouTube Music songs can be shared in this format."));
    const int seconds = qBound(0, song.value("durationSeconds").toInt(), 86400);
    rows.append(QJsonArray{id, label(song.value("title").toString(), 240),
                           label(song.value("artist").toString(), 180), seconds});
  }
  QByteArray data = encode(title, rows);
  if (data.size() > maxBytes) {
    for (qsizetype i = 0; i < rows.size(); ++i) {
      auto row = rows.at(i).toArray();
      row[1] = fit(row.at(1).toString(), 260);
      row[2] = fit(row.at(2).toString(), 170);
      rows[i] = row;
    }
    data = encode(title, rows);
  }
  if (data.size() > maxBytes) return error(tr("This set is too large to export."));
  QSaveFile out(path);
  if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit())
    return error(tr("Could not write the set. Choose another location."));
  return {{"bytes", data.size()}, {"count", rows.size()}};
}

QVariantMap DjSetFile::read(const QUrl &file) const {
  QFile in(setPath(file));
  if (in.fileName().isEmpty() || !in.open(QIODevice::ReadOnly))
    return error(tr("Choose a local .limix file."));
  const auto data = in.read(maxBytes + 1);
  if (data.size() > maxBytes || !in.atEnd())
    return error(tr("This file exceeds the 4.9 MB limit."));
  const auto obj = QJsonDocument::fromJson(data).object();
  const auto rows = obj.value("tracks").toArray();
  const auto name = label(obj.value("title").toString(), 150);
  if (obj.value("format").toString() != "limix" || obj.value("version").toInt() != 1
      || name.isEmpty() || rows.isEmpty() || rows.size() > maxTracks)
    return error(tr("This is not a supported Limusic set."));
  QVariantList songs;
  songs.reserve(rows.size());
  for (const auto &entry : rows) {
    const auto row = entry.toArray();
    const QString id = row.at(0).toString();
    const int seconds = row.at(3).toInt(-1);
    if (row.size() != 4 || !videoId(id) || !row.at(1).isString() || !row.at(2).isString()
        || seconds < 0 || seconds > 86400)
      return error(tr("The set contains an invalid song at row %1.").arg(songs.size() + 1));
    auto title = label(row.at(1).toString(), 240);
    QVariantMap song{{"id", id}, {"type", "song"}, {"title", title.isEmpty() ? id : title},
                     {"artist", label(row.at(2).toString(), 180)}};
    if (seconds) song.insert("durationSeconds", seconds);
    songs.append(song);
  }
  return {{"title", name}, {"tracks", songs}};
}
