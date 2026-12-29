// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <algorithm>
#include <utility>

namespace djwords {
namespace detail {
struct Line {
  double at;
  QStringList words;
  bool question;
};

inline QStringList tokens(const QString &text) {
  if (text.isEmpty() || text.size() > 200) return {};
  static const QRegularExpression metadata(QStringLiteral(R"([\[\]{}()<>:♪♫\r\n]|\b(?:chorus|instrumental|lyrics|verse|intro|outro)\b)"),
                                            QRegularExpression::CaseInsensitiveOption);
  if (text.contains(metadata)) return {};
  const auto normalized = text.normalized(QString::NormalizationForm_KC).toCaseFolded()
                              .replace(QChar(0x2019), QLatin1Char('\''));
  static const QRegularExpression word(QStringLiteral(R"(\p{L}[\p{L}\p{M}]*(?:'[\p{L}\p{M}]+)?)"));
  QStringList result;
  auto it = word.globalMatch(normalized);
  while (it.hasNext()) {
    if (result.size() == 24) return {};
    result.append(it.next().captured());
  }
  return result;
}

enum class Section { None, Verse, Hook, Other };

inline Section heading(const QString &text) {
  static const QRegularExpression label(QStringLiteral(
      R"(^[\[(]?\s*(chorus|refrain|hook|verse|pre[- ]?chorus|post[- ]?chorus|intro|bridge|outro|instrumental|breakdown|drop|solo)(?:\s+(?:\d+|[ivx]+))?(?:\s*:\s*[^\]\)]*)?\s*[\])]?$)"),
      QRegularExpression::CaseInsensitiveOption);
  const auto match = label.match(text);
  if (!match.hasMatch()) return Section::None;
  const auto role = match.captured(1).toLower();
  if (role == "chorus" || role == "refrain" || role == "hook") return Section::Hook;
  if (role == "verse") return Section::Verse;
  return Section::Other;
}

struct Part {
  double start, end;
  QString key;
  Section section;
  bool heading, stop, repeated = false;
};

inline QJsonArray phrases(const QJsonArray &rows) {
  QList<Part> parts;
  QHash<QString, QPair<double, double>> occurrences;
  auto section = Section::None;
  bool marked = false;
  double last = -1., blockedUntil = -1.;
  for (qsizetype i = 0; i < std::min<qsizetype>(1000, rows.size()); ++i) {
    const auto row = rows.at(i).toArray();
    const double start = row.at(0).toDouble(-1.), end = row.at(1).toDouble(-1.);
    const auto text = row.at(2).toString().trimmed();
    if (!(start >= 0. && start >= last && start < 3600.) || text.isEmpty() || text.size() > 200) continue;
    last = start;
    if (const auto label = heading(text); label != Section::None) {
      section = label;
      marked = true;
      continue;
    }
    if (!(end >= start + .2 && end <= start + 12. && end <= 3600.)) continue;
    const auto words = tokens(text);
    if (words.isEmpty() || words.size() > 1. + 8.*(end-start)) continue;
    // Never promote overlapping captions to independent boundaries.
    if (start + .04 < blockedUntil) {
      blockedUntil = std::max(blockedUntil, end);
      continue;
    }
    if (!parts.isEmpty() && parts.last().end > start + .04) {
      blockedUntil = std::max(parts.takeLast().end, end);
      continue;
    }
    auto key = words.join(' ');
    if (key.size() < 8 || std::all_of(words.cbegin(), words.cend(), [&](const auto &w) {
          return w == words.first() && w.size() < 8;
        })) key.clear();
    const auto stop = QStringLiteral(".!?…。！？").contains(text.back());
    parts.append({start, end, key, section, marked, stop});
    marked = false;
  }
  if (parts.isEmpty()) return {};
  for (const auto &line : std::as_const(parts)) {
    if (line.key.isEmpty()) continue;
    auto it = occurrences.find(line.key);
    if (it == occurrences.end()) occurrences.insert(line.key, {line.start, line.start});
    else it->second = line.start;
  }
  for (auto &line : parts) {
    if (line.key.isEmpty()) continue;
    const auto range = occurrences.value(line.key);
    line.repeated = std::max(line.start - range.first, range.second - line.start) >= 8.;
  }
  const auto boundary = [&](qsizetype i) {
    if (i == parts.size()) return .32;
    const auto &next = parts.at(i);
    if (next.heading) return .82;
    if (!i) return .32;
    const auto &prior = parts.at(i-1);
    const double gap = next.start - prior.end;
    if (gap >= 1.) return .84;
    if (gap >= .55 || (gap >= .30 && prior.stop)) return .63;
    if (prior.repeated != next.repeated) return .54;
    // Many line-only files substitute the following start for a missing end.
    return gap <= .04 ? .16 : .29;
  };
  QJsonArray result;
  qsizetype first = 0;
  int repeated = 0;
  for (qsizetype i = 0; i < parts.size(); ++i) {
    const auto &line = parts.at(i);
    if (line.repeated) ++repeated;
    const auto count = i - first + 1;
    const auto &begin = parts.at(first);
    const double after = boundary(i+1);
    if (i+1 < parts.size() && after < .5 && count < 4 && parts.at(i+1).end - begin.start <= 14.) continue;
    const double repeat = double(repeated)/count;
    double recurrence = repeat * (count > 1 ? .92 : .59);
    if (begin.section == Section::Hook) recurrence = .42 + .56*repeat;
    if (begin.section == Section::Verse) recurrence *= .65;
    result.append(QJsonArray{begin.start, line.end, recurrence, .5*(boundary(first) + after)});
    first = i+1;
    repeated = 0;
  }
  return result;
}

inline bool distinctive(const QString &word) {
  if (word.size() < 5 || word.size() > 28 || word.contains('\'')) return false;
  static const auto weak = QStringLiteral(
      " about after again alone always another anything around alright babies beautiful because "
      " before being believe better break bridge bring cause could dance dancing doing dream dreams "
      " every everybody everyone everything feeling feels forever gonna gotta happy heart hello honey house "
      " hurts inside leave light lights little looks lover loving maybe might money music never "
      " night nights nothing official other party people please ready remix right should somebody someone "
      " something sorry sound start still sweet their there these think those through throw tired today "
      " together tonight wanna watch where which while whole world would wrong years yours yourself yeahs yeahh ");
  if (weak.contains(" " + word + " ")) return false;
  int distinct = 0;
  for (int i = 0; i < word.size(); ++i)
    if (word.indexOf(word.at(i)) == i && ++distinct >= 4) return true;
  return false;
}

inline bool reply(const Line &out, const Line &in) {
  const auto &q = out.words, &a = in.words;
  if (!out.question || in.question || q.size() < 3) return false;
  static const auto aux = QStringLiteral(" are can could did do does has have is should will would ");
  static const auto subject = QStringLiteral(" i you we he she it they ");
  if (q.first() == "why" && q.size() >= 4 && aux.contains(" " + q.at(1) + " "))
    return subject.contains(" " + q.at(2) + " ") && a.first() == "because" && a.size() >= 3;
  if (!aux.contains(" " + q.first() + " ") || !subject.contains(" " + q.at(1) + " ")) return false;
  if (a.first() != "yes" && a.first() != "no" && a.first() != "yeah" && a.first() != "nope") return false;
  if (a.size() == 1) return true;
  if (q.at(1) == "you") return a.at(1) == "i" || a.at(1) == "we";
  if (q.at(1) == "i") return a.at(1) == "you";
  return a.at(1) == q.at(1);
}

inline QList<Line> collect(const QJsonArray &rows, bool outgoing, double length, QJsonArray &times) {
  QList<Line> cues;
  double previous = -1.;
  for (qsizetype i = 0; i < std::min<qsizetype>(1000, rows.size()); ++i) {
    const auto row = rows.at(i).toArray();
    const double start = row.at(0).toDouble(-1.), end = row.at(1).toDouble(-1.);
    if (!(start >= 0 && start < 3600 && end >= start && end < start + 25.)) continue;
    times.append(QJsonArray{start, end});
    const double prior = previous;
    previous = std::max(previous, end);
    if (end - start < .2 || end - start > 12. || prior > start + .04) continue;
    if (outgoing ? (end < length - 66. || end > length) : start >= 84.) continue;
    // Some LRC readers substitute the next line's start for the end of this one.
    if (i + 1 < rows.size()) {
      const double next = rows.at(i + 1).toArray().at(0).toDouble(-1.);
      if (next >= 0 && next <= (outgoing ? end : start) + .04) continue;
    }
    if (!outgoing && cues.size() >= 40) continue;
    const auto text = row.at(2).toString().trimmed();
    const auto words = tokens(text);
    if (words.isEmpty() || words.size() > 1. + 8. * (end - start)) continue;
    cues.append({outgoing ? end : start, words, text.endsWith('?')});
    if (cues.size() > 40) cues.removeFirst();
  }
  return cues;
}
} // namespace detail

// The worker gets numeric hints only. Acoustic evidence must confirm each boundary.
inline void append(QJsonObject &request, const QJsonArray &out, const QJsonArray &in, double outgoingDuration) {
  QJsonArray exits, entries, matches;
  const auto left = detail::collect(out, true, outgoingDuration, exits);
  const auto right = detail::collect(in, false, outgoingDuration, entries);
  request.insert("outgoingLines", exits);
  request.insert("incomingLines", entries);
  request.insert("outgoingPhrases", detail::phrases(out));
  request.insert("incomingPhrases", detail::phrases(in));
  request.remove("wordplay");
  if (!(outgoingDuration >= 45. && outgoingDuration <= 3600.) || left.isEmpty() || right.isEmpty()) return;
  for (auto it = left.crbegin(); it != left.crend(); ++it) {
    const auto &ending = it->words.last();
    const bool link = detail::distinctive(ending);
    int options = 0;
    for (const auto &cue : right) {
      int kind = 0;
      if (detail::reply(*it, cue)) kind = 2;
      else if (link && ending == cue.words.first() && it->words != cue.words) kind = 1;
      if (!kind) continue;
      matches.append(QJsonArray{it->at, cue.at, kind});
      if (matches.size() == 6 || ++options == 2) break;
    }
    if (matches.size() == 6) break;
  }
  if (!matches.isEmpty()) request.insert("wordplay", matches);
}

// Read a populated deck again only when its partner arrives, to recover cross-song links.
template<class Reader>
inline void refresh(QJsonObject &request, const Reader &read, const QString &outgoing, const QString &incoming,
                    double duration) {
  const bool needOut = request.value("outgoingLines").toArray().isEmpty();
  const bool needIn = request.value("incomingLines").toArray().isEmpty();
  auto left = needOut ? read(outgoing) : QJsonArray{};
  auto right = needIn ? read(incoming) : QJsonArray{};
  if (left.isEmpty() && right.isEmpty()) return;
  if (!needOut) left = read(outgoing);
  if (!needIn) right = read(incoming);
  QJsonObject updates;
  append(updates, left, right, duration);
  for (auto it = updates.begin(); it != updates.end(); ++it)
    if (!it.value().toArray().isEmpty()) request.insert(it.key(), it.value());
}
} // namespace djwords
