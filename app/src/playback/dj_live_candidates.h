// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "adaptive_mix/adaptive_mix_controller.h"
#include "dj_audition_score.h"
#include "dj_identity.h"
#include "dj_session.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace djlive {
inline QString id(const QVariant &item) { return item.toMap().value("id").toString(); }

inline bool matches(const djbeat::Prepared &plan, const QString &from, const QString &to,
                    const DjSession::ScanSettings &settings, double position) {
  return plan.from == from && plan.to == to && settings.matches(plan.quality, plan.intensity) &&
         !plan.pcm.isEmpty() && plan.pcm.size() == plan.header["bytes"].toInteger(-1) &&
         plan.header["outgoingStart"].toDouble() > position && djbeat::confirmedStem(plan.header);
}

// B cannot start mixing into C until the selected A→B arrangement hands back B.
struct Handoff {
  QString pair;
  double resume{};
  double after(const djbeat::Prepared &plan) const {
    if (pair == djbeat::planKey(plan.from, plan.to)) return resume;
    return plan.header["incomingCue"].toDouble() + plan.header["duration"].toDouble();
  }
};

inline Handoff currentMix(const AdaptiveMixController &mix) {
  if (!mix.ready()) return {};
  return {mix.pair(), mix.incomingCue() + mix.duration()};
}

inline double tailPosition(const DjSession &session, const QVariantMap &current, const QVariantList &queue,
                           double position, const Handoff &active) {
  if (queue.isEmpty()) return position;
  const auto from = queue.size() == 1 ? id(current) : id(queue.at(queue.size() - 2));
  const auto it = session.prepared.constFind(djbeat::planKey(from, id(queue.last())));
  return it == session.prepared.cend() ? std::numeric_limits<double>::infinity() : active.after(*it);
}

// Retain only adjacent plans. A skip, edit or refined handoff can invalidate a later cue.
inline int retainPlans(DjSession &session, QString from, const QVariantList &queue,
                       const DjSession::ScanSettings &settings, const Handoff &active = {}) {
  djbeat::Plans live;
  int count = 0;
  double resume = 0.;
  for (const auto &item : queue) {
    const QString to = id(item), key = djbeat::planKey(from, to);
    const auto plan = session.prepared.constFind(key);
    if (plan == session.prepared.cend() || !matches(*plan, from, to, settings, resume)) break;
    resume = active.after(*plan);
    live.insert(key, *plan);
    ++count;
    from = to;
  }
  session.prepared = std::move(live);
  return count;
}

struct Matches {
  QJsonArray pairs;
  QSet<int> retry;
};

// The batch timeout can leave good beatmatches untested. Give each a
// dedicated audition once, without recycling rejected renders.
inline Matches stemMatches(DjSession &session, const QString &anchor, const QVariantList &batch,
                           const QJsonArray &pairs, const QJsonArray &clocks, const djbeat::Plans &plans,
                           const QSet<QString> &tried, double position) {
  Matches matches;
  QList<std::pair<double, int>> pending;
  for (const auto &item : pairs) {
    const auto edge = item.toArray();
    if (edge.at(0).toInt(-1) != 0 || edge.size() < 11 ||
        !djbeat::viable(edge, clocks, int(batch.size()))) continue;
    const int index = edge.at(1).toInt() - 1;
    const auto to = id(batch.at(index)), key = djbeat::planKey(anchor, to);
    if (session.stemTried.contains(key)) continue;
    const auto plan = plans.constFind(key);
    if (plan != plans.cend() && djbeat::provenRemix(edge) &&
        djlive::matches(*plan, anchor, to, session.scanSettings, position)) {
      matches.pairs.append(item);
    } else if (batch.size() > 1 && !tried.contains(key) && !session.stemPending.contains(key)) {
      pending.append({djbeat::quality(edge), index});
      session.stemPending.insert(key);
      matches.retry.insert(index);
    }
  }
  for (const auto &key : tried) {
    if (session.stemTried.size() >= 256) break;
    if (key.startsWith(anchor + '\n')) session.stemTried.insert(key);
  }
  std::sort(pending.begin(), pending.end());
  for (const auto &choice : std::as_const(pending)) session.pool.prepend(batch.at(choice.second));
  return matches;
}

template<typename Cached, typename Eligible>
void reuseCandidates(DjSession &session, QVariantList &batch, bool full,
                     const Cached &cached, const Eligible &eligible) {
  constexpr int reuseLimit = 16, compareCached = 6;
  int reused = 0;
  // Leave room in the buffered sample for the anchor and both fresh songs.
  if (full) {
    int budget = 32;
    for (auto it = session.pool.begin(); it != session.pool.end() && reused < compareCached && budget-- > 0;) {
      const auto row = it->toMap();
      if (!cached(row)) { ++it; continue; }
      it = session.pool.erase(it);
      if (!eligible(row)) continue;
      batch.append(row);
      ++reused;
    }
  }
  while (!session.standby.isEmpty() && reused < (full ? compareCached : reuseLimit)) {
    const auto row = session.standby.takeFirst().toMap();
    if (!cached(row) || !eligible(row)) continue;
    batch.append(row);
    ++reused;
  }
}

inline QVariantList boundaryPair(const QVariantList &batch, const QJsonArray &pairs, const QJsonArray &clocks,
                                 const djidentity::Songs &played, djidentity::Songs &blocked,
                                 const QSet<QString> &rejected) {
  QVariantList result;
  double best = std::numeric_limits<double>::lowest();
  QSet<int> excluded;
  for (int i = 0; i < batch.size(); ++i) {
    const djidentity::Song song(batch.at(i).toMap());
    if (played.contains(song) || !blocked.insert(song)) excluded.insert(i + 1);
  }
  for (const auto &item : pairs) {
    const auto edge = item.toArray();
    const int from = edge.at(0).toInt(), to = edge.at(1).toInt();
    if (from < 1 || !djbeat::viable(edge, clocks, int(batch.size()))) continue;
    if (excluded.contains(from) || excluded.contains(to)) continue;
    const auto a = batch.at(from - 1).toMap(), b = batch.at(to - 1).toMap();
    if (rejected.contains(id(a) + '\n' + id(b))) continue;
    const double fit = djbeat::quality(edge);
    if (fit > best) { result = {a, b}; best = fit; }
  }
  return result;
}
} // namespace djlive
