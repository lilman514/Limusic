// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QJsonArray>
#include <QList>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>
#include <vector>

namespace djbeat {
struct Result {
  QList<int> order;
  int matches{0};
};

struct QueueHints {
  std::vector<bool> fixed;
  std::vector<std::vector<double>> quality;
};

// Keep several possible routes so that one attractive dead end cannot dictate the set.
inline Result select(int size, const QJsonArray &pairs, int limit, int first = 0,
                     const QueueHints *hints = nullptr) {
  limit = std::min(size, limit);
  if (limit < 1 || first < 0 || first >= size) return {};
  if (limit == 1) return {{first}, 0};
  std::vector<std::vector<int>> next(size);
  for (const auto &item : pairs) {
    const auto pair = item.toArray();
    if (pair.size() < 5) continue;
    const int from = pair.at(0).toInt(-1), to = pair.at(1).toInt(-1);
    const double bpm = pair.at(2).toDouble();
    if (from < 0 || from >= size || to <= 0 || to >= size || from == to ||
        !std::isfinite(bpm) || bpm <= 0 || pair.at(3).toInt() <= 0 || !pair.at(4).isBool()) continue;
    next[from].push_back(to);
  }
  bool any = false;
  for (auto &row : next) {
    std::sort(row.begin(), row.end());
    row.erase(std::unique(row.begin(), row.end()), row.end());
    any |= !row.empty();
  }
  if (!any) {
    Result plain{{first}, 0};
    for (int i = 0; plain.order.size() < limit; ++i)
      if (i != first) plain.order.append(i);
    return plain;
  }

  struct Path {
    Result result;
    qint64 rank;
    double quality;
  };
  struct Step {
    int parent, track, matches, potential;
    qint64 rank;
    double quality;
  };
  constexpr int width = 48;
  std::vector<Path> paths{Path{Result{{first}, 0}, 0, 0.}};
  std::vector<Step> steps;
  std::vector<int> used(size), entry(size), outgoing(size), soleTarget(size), linked(size);
  for (int depth = 1; depth < limit; ++depth) {
    const int left = limit - depth - 1;
    steps.clear();
    for (int p = 0; p < int(paths.size()); ++p) {
      const auto &path = paths[p];
      for (auto *v : {&used, &entry, &outgoing, &soleTarget, &linked})
        std::fill(v->begin(), v->end(), 0);
      for (int i : path.result.order) used[i] = 1;
      for (int i : next[path.result.order.last()]) linked[i] = 1;

      // Bound later matches by the available sources and destinations in the unused subgraph.
      int entries = 0, exits = 0;
      for (int i = 0; i < size; ++i) {
        if (used[i]) continue;
        int target = 0;
        for (int j : next[i]) {
          if (used[j]) continue;
          if (++entry[j] == 1) ++entries;
          if (++outgoing[i] == 1) ++exits;
          target = j;
        }
        if (outgoing[i] == 1) ++soleTarget[target];
      }
      for (int i = 0; i < size; ++i) {
        if (used[i]) continue;
        if (hints && i != depth && (hints->fixed[depth] || hints->fixed[i])) continue;
        if (depth == 1 && (!hints || !hints->fixed[depth]) && !next[first].empty() && !linked[i]) continue;
        const int matches = path.result.matches + linked[i];
        const int remaining = std::min({entries - (entry[i] > 0), exits - soleTarget[i],
                                        left - (left > 0 && !outgoing[i])});
        const auto rank = path.rank + qint64(i) * (left + 1);
        const double quality = hints ? hints->quality[path.result.order.last()][i] / (1. + .25 * (depth - 1)) : 0.;
        steps.push_back({p, i, matches, matches + remaining, rank, path.quality + quality});
      }
    }
    const int count = std::min(width, int(steps.size()));
    std::partial_sort(steps.begin(), steps.begin() + count, steps.end(), [](const Step &a, const Step &b) {
      if (a.potential != b.potential) return a.potential > b.potential;
      if (a.matches != b.matches) return a.matches > b.matches;
      if (a.quality != b.quality) return a.quality > b.quality;
      return std::tie(a.rank, a.parent, a.track) < std::tie(b.rank, b.parent, b.track);
    });
    std::vector<Path> keep;
    keep.reserve(count);
    for (int i = 0; i < count; ++i) {
      const auto &s = steps[i];
      auto order = paths[s.parent].result.order;
      order.append(s.track);
      keep.push_back({{std::move(order), s.matches}, s.rank, s.quality});
    }
    paths.swap(keep);
  }
  return paths.front().result;
}
inline bool viable(const QJsonArray &row, const QJsonArray &clocks, int size) {
  if (row.size() < 7 || row.size() > 12) return false;
  for (int i = 10; i < row.size(); ++i) {
    const double fit = row.at(i).toDouble(-1.);
    if (!(fit >= 0. && fit <= 1.)) return false;
  }
  if (row.size() >= 9 && (!row.at(8).isBool() || (row.at(8).toBool() && !row.at(4).toBool()))) return false;
  if (row.size() >= 10) {
    const double energy = row.at(9).toDouble(-1.);
    if (!(energy >= 0. && energy <= 1.)) return false;
  }
  if (row.size() >= 8) {
    const double similarity = row.at(7).toDouble(-1.);
    if (!(similarity >= 0. && similarity <= 1.)) return false;
  }
  const int from = row.at(0).toInt(-1), to = row.at(1).toInt(-1);
  const double handoff = row.at(5).toDouble(), start = row.at(6).toDouble();
  if (from < 0 || from > size || to < 1 || to > size || from == to ||
      row.at(2).toDouble() <= 0 || row.at(3).toInt() < 8 || handoff < 3. || start < 6. ||
      handoff >= start || start > 66.1) return false;
  const auto clock = clocks.at(to).toArray();
  return clocks.isEmpty() || (clock.at(1).toDouble() > 0 && clock.at(3).toDouble() >= .61);
}

inline double quality(const QJsonArray &row) {
  const double handoff = row.at(5).toDouble(), start = row.at(6).toDouble();
  const double timing = .07 * std::min(14., handoff) + .015 * std::min(22., start);
  // Missing percussion evidence is neutral. Limit its influence to +/- two
  // seconds of handoff lead so a strong groove cannot rescue a late cut.
  const double drums = row.size() >= 8 ? .28 * (row.at(7).toDouble() - .5) : 0.;
  // Prefer a verified two-bar kick pattern, with extra room for a
  // percussion lead-in. An early exit still outweighs the bonus.
  const double groove = row.size() >= 9 && row.at(8).toBool() ? (row.at(3).toInt() >= 12 ? .26 : .18) : 0.;
  // Prefer sustained bass after the handoff over a small lead in exit time.
  const double energy = row.size() >= 10 ? .95 * (row.at(9).toDouble() - .5) : 0.;
  // Keep the same baseline for untested songs. A failed stem trial still
  // leaves the original beatmatch available to play.
  const double forecast = row.at(10).toDouble(.5) - .5;
  const double bonus = 2.4 * std::max(0., row.at(11).toDouble() - .38);
  const double layers = 1.65 * forecast + bonus;
  return timing + drums + groove + energy + layers + (row.at(4).toBool() ? .2 : 0.);
}

inline double openingQuality(const QJsonArray &link, int candidates) {
  return quality(link) - .35 * (link[1].toInt() - 1) / std::max(1, candidates)
         - .025 * link[0].toInt();
}

// Preserve the opening pair. Compare complete running orders without the
// short horizon used to choose the next song during playback.
inline void reviewSet(Result &path, const QueueHints &hints, const QJsonArray &pairs) {
  const int size = int(path.order.size());
  if (size < 4) return;
  struct Link { bool eligible = false; double fit = -1.; };
  std::vector<std::vector<Link>> links(size, std::vector<Link>(size));
  for (const auto &item : pairs) {
    const auto row = item.toArray();
    links[row.at(0).toInt()][row.at(1).toInt()] = {true, row.size() >= 10 ? row.at(9).toDouble() : -1.};
  }
  struct Score {
    int matches = 0, measured = 0, weak = 0;
    double fit = 0., weakest = 1., quality = 0.;
  };
  const auto assess = [&] {
    Score s;
    for (int k = 1; k < size; ++k) {
      const int a = path.order.at(k-1), b = path.order.at(k);
      const auto [eligible, value] = links[a][b];
      if (!eligible) continue;
      ++s.matches;
      s.quality += hints.quality[a][b];
      if (value < 0.) continue;
      ++s.measured;
      s.weak += value < .5;
      s.fit += value;
      s.weakest = std::min(s.weakest, value);
    }
    return s;
  };
  auto current = assess();
  if (!current.measured) return;
  // At most 50 upcoming songs. A bounded search only reads cached links.
  for (int pass = 0; pass < 8; ++pass) {
    int left = -1, right = -1;
    auto best = current;
    for (int i = 2; i < size; ++i) {
      if (hints.fixed[i]) continue;
      for (int j = 2; j < size; ++j) {
        if (i == j || std::any_of(hints.fixed.begin() + std::min(i, j), hints.fixed.begin() + std::max(i, j) + 1,
                                  [](bool fixed) { return fixed; })) continue;
        path.order.move(i, j);
        const auto candidate = assess();
        path.order.move(j, i);
        if (candidate.matches < current.matches || candidate.measured < current.measured ||
            candidate.weak > current.weak || candidate.weakest < current.weakest || candidate.quality < current.quality ||
            candidate.fit/candidate.measured < current.fit/current.measured + .001) continue;
        if (std::tie(candidate.matches, candidate.quality, candidate.fit) <=
            std::tie(best.matches, best.quality, best.fit)) continue;
        best = candidate;
        left = i;
        right = j;
      }
    }
    if (left < 0) break;
    path.order.move(left, right);
    path.matches = best.matches;
    current = best;
  }
}

// The current song occupies slot zero. Keep every playlist occurrence,
// including unavailable rows, even across a break in the beat chain.
inline Result reorder(const QStringList &ids, const QJsonArray &pairs, const QJsonArray &clocks,
                      const QJsonArray &measured) {
  const int size = int(ids.size());
  if (size < 2 || size > 51) return {};
  QueueHints hints{std::vector<bool>(size, true), std::vector(size, std::vector<double>(size))};
  for (const auto &item : measured) {
    const int i = item.toInt(-1);
    if (i >= 0 && i < size && !ids[i].isEmpty()) hints.fixed[i] = false;
  }
  QJsonArray eligible;
  for (const auto &item : pairs) {
    const auto row = item.toArray();
    if (!viable(row, clocks, size - 1)) continue;
    const int from = row.at(0).toInt(), to = row.at(1).toInt();
    if (hints.fixed[from] || hints.fixed[to] || ids[from] == ids[to]) continue;
    const double room = std::clamp((row.at(3).toInt() - 8) / 16., 0., 1.);
    hints.quality[from][to] = quality(row) + .18 * room;
    eligible.append(row);
  }
  auto path = select(size, eligible, size, 0, &hints);
  reviewSet(path, hints, eligible);
  path.order.removeFirst();
  for (int &index : path.order) --index;
  return path;
}

inline bool provenRemix(const QJsonArray &row) {
  return row.size() == 12 && row.at(11).toDouble() >= .70;
}

// Indices include the opener, just as they do in the worker's pair list.
inline Result opening(const QList<int> &ranked, const QJsonArray &pairs, const QJsonArray &clocks,
                      int limit, const QList<int> &openers) {
  struct Link { int to; double score; bool remix; };
  struct Path { QList<int> order; double score; bool remix; };
  const auto better = [](const Path &a, const Path &b) {
    if (a.remix != b.remix) return a.remix;
    if (a.score != b.score) return a.score > b.score;
    return a.order < b.order;
  };
  const int size = int(ranked.size());
  limit = std::min(limit, size);
  if (limit < 1) return {};
  std::vector<std::vector<Link>> edges(size + 1);
  for (const auto &item : pairs) {
    const auto row = item.toArray();
    if (!viable(row, clocks, size)) continue;
    const int from = row.at(0).toInt(), to = row.at(1).toInt();
    const int rank = ranked.indexOf(to - 1);
    if (rank < 0) continue;
    edges[from].push_back({to, quality(row) - .35 * rank / size, provenRemix(row)});
  }
  std::vector<Path> front;
  for (const int opener : openers)
    if (opener >= 0 && opener <= size && !edges[opener].empty())
      front.push_back({{opener}, -.025 * opener, false});
  Path winner{{}, 0., false};
  // Look one link beyond the promised queue so a close choice can avoid a dead end.
  for (int n = 0; n < std::min(size, limit + 1); ++n) {
    std::vector<Path> candidates;
    for (const auto &path : front) {
      for (const auto &link : edges[path.order.last()]) {
        if (path.order.contains(link.to)) continue;
        auto route = path;
        route.order.append(link.to);
        if (!n) {
          route.remix = link.remix;
          route.score += link.score;
        } else {
          // The first continuation is worth more than distant options.
          route.score += (n == 1 ? .25 : 0.) + (.07 + .28 * std::clamp(link.score / 2., 0., 1.)) / n;
        }
        if (winner.order.isEmpty() || better(route, winner)) winner = route;
        candidates.push_back(std::move(route));
      }
    }
    if (candidates.empty()) break;
    const int keep = std::min(48, int(candidates.size()));
    std::partial_sort(candidates.begin(), candidates.begin() + keep, candidates.end(), better);
    candidates.resize(keep);
    front = std::move(candidates);
  }
  if (winner.order.isEmpty()) return {};
  if (winner.order.size() > limit + 1) winner.order.resize(limit + 1);
  return {winner.order, int(winner.order.size()) - 1};
}

inline Result chain(const QList<int> &ranked, const QJsonArray &pairs, const QJsonArray &clocks, int limit) {
  auto path = opening(ranked, pairs, clocks, limit, {0});
  if (path.order.isEmpty()) return {};
  path.order.removeFirst();
  for (int &index : path.order) --index;
  return path;
}
} // namespace djbeat
