// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QVariant>
#include <algorithm>
#include <cmath>

namespace djidentity {
inline QString compact(QString text) {
  static const QRegularExpression punctuation(R"([^\p{L}\p{N}]+)");
  return text.remove(punctuation);
}

struct Song {
  QString id, title, numbers;
  QStringList artists, credits;
  double seconds;

  explicit Song(const QVariantMap &track)
      : id(track.value("id").toString()), seconds(track.value("durationSeconds").toDouble()) {
    static const QRegularExpression credit(R"(\s+-\s+topic$|\s+(?:feat(?:uring)?\.?|ft\.?|with|x|&)\s+|,\s+)");
    static const QRegularExpression suffix(
        R"(\s*(?:[-–—(\[]\s*|\s+(?=official ))(?:(?:official|musick?|video|audio|lyrics?|visuali[sz]er|hd|4k|radio edit|(?:album|single) version|remaster(?:ed)?(?: \d{4})?)\s*)+[)\]]?\s*$)");
    static const QRegularExpression guest(R"(\s*[(\[]\s*(?:feat(?:uring)?\.?|ft\.?|with)\s+[^)\]]+[)\]])");
    static const QRegularExpression dash(R"(\s+[-–—]\s+)");
    static const QRegularExpression nonDigits(R"(\D+)");
    const auto artist = [&](const QString &name, bool primary = true) {
      const auto parts = name.normalized(QString::NormalizationForm_KC).toCaseFolded().split(credit, Qt::SkipEmptyParts);
      for (const auto &part : parts) {
        auto key = compact(part).replace('0', 'o');
        if (key.isEmpty()) continue;
        credits.append(key);
        if (primary) artists.append(key);
        primary = false;
      }
    };
    artist(track.value("artist").toString());
    const auto names = track.value("artists").toStringList();
    for (int i = 0; i < names.size(); ++i) artist(names[i], i == 0);
    const auto ids = track.value("artistBrowseIds").toStringList();
    for (int i = 0; i < ids.size(); ++i) {
      if (ids[i].isEmpty()) continue;
      credits.append("id:" + ids[i]);
      if (i == 0) artists.append(credits.last());
    }
    auto text = track.value("title").toString().normalized(QString::NormalizationForm_KC).toCaseFolded().simplified();
    const bool video = text.contains("official") || track.value("type") == "video";
    text.remove(guest).remove(suffix);
    const auto split = dash.match(text);
    if (split.hasMatch()) {
      const auto prefix = text.left(split.capturedStart());
      if (video || artists.contains(compact(prefix).replace('0', 'o'))) {
        artist(prefix);
        text = text.mid(split.capturedEnd());
      }
    }
    artists.removeDuplicates();
    credits.removeDuplicates();
    title = compact(text);
    numbers = QString(title).remove(nonDigits);
  }

  // Allow misspelled upload titles only for long names with closely matching runtimes.
  bool sameTitle(const Song &other) const {
    if (title.isEmpty()) return false;
    const auto &b = other.title;
    if (title == b) return true;
    if (!(seconds > 0 && other.seconds > 0 && std::abs(seconds - other.seconds) <= 3) ||
        numbers != other.numbers || std::min(title.size(), b.size()) < 12 ||
        std::max(title.size(), b.size()) > 96 || std::abs(title.size() - b.size()) > 2) return false;
    int edits[97];
    for (int j = 0; j <= b.size(); ++j) edits[j] = j;
    for (int i = 1; i <= title.size(); ++i) {
      int diagonal = edits[0], best = edits[0] = i;
      for (int j = 1; j <= b.size(); ++j) {
        const int above = edits[j];
        edits[j] = std::min({above + 1, edits[j - 1] + 1, diagonal + (title.at(i - 1) != b.at(j - 1))});
        diagonal = above;
        best = std::min(best, edits[j]);
      }
      if (best > 2) return false;
    }
    return edits[b.size()] <= 2;
  }
};

class Songs {
  QSet<QString> ids;
  QMultiHash<QString, Song> byArtist;
public:
  bool contains(const Song &song) const {
    if (!song.id.isEmpty() && ids.contains(song.id)) return true;
    for (const auto &artist : song.credits) {
      const auto range = byArtist.equal_range(artist);
      for (auto it = range.first; it != range.second; ++it) {
        const Song &other = it.value();
        // Official videos can add time and reorder the same credits.
        if (!song.title.isEmpty() && song.title == other.title) return true;
        if (song.artists.contains(artist) && other.artists.contains(artist) && song.sameTitle(other))
          return true;
      }
    }
    return false;
  }
  bool insert(const Song &song) {
    if (contains(song)) return false;
    if (!song.id.isEmpty()) ids.insert(song.id);
    for (const auto &artist : song.credits) byArtist.insert(artist, song);
    return true;
  }
  bool insert(const QVariantMap &row) { return insert(Song(row)); }
  void add(const QVariantList &list) {
    for (const auto &item : list) insert(item.toMap());
  }
};
} // namespace djidentity
