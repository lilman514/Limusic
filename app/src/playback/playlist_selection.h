// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QJsonObject>
#include <QVariantList>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace playlist_selection {

// Consider the half and double pulse without changing the recording.
inline double closestPulse(double bpm, double target) {
  if (!std::isfinite(bpm) || bpm < 30 || bpm > 300) return 0;
  if (!(target > 0)) return bpm;
  double nearest = bpm;
  for (const auto candidate : {bpm * 2., bpm / 2.}) {
    if (std::abs(candidate - target) < std::abs(nearest - target)) nearest = candidate;
  }
  return nearest;
}

template <typename Lookup>
QVariantList select(const QVariantList &tracks, int limit, Lookup lookup) {
  QVariantList selected;
  double pulse = 0, balance = 0;
  for (const auto &value : tracks) {
    if (selected.size() >= limit) break;
    auto song = value.toMap();
    const auto info = lookup(song.value("id").toString());
    const auto tempo = closestPulse(info.value("bpm").toDouble(), pulse);
    const auto bass = info.value("subBassRatio");
    if (tempo == 0 || !bass.isDouble() || !std::isfinite(bass.toDouble())) continue;
    if (selected.isEmpty()) {
      pulse = tempo;
      balance = bass.toDouble();
    } else if (std::abs(tempo / pulse - 1) > .06 || std::abs(bass.toDouble() - balance) > .35) {
      continue;
    }
    song.insert("mixBpm", qRound(tempo));
    selected.append(song);
  }
  return selected;
}

// Catalog-only queues have no decoded audio. Leave unknown songs in their own slots.
inline QList<int> byTempo(double current, const QList<double> &tempos) {
  QList<int> order(tempos.size());
  std::iota(order.begin(), order.end(), 0);
  for (int slot = 0; slot < order.size(); ++slot) {
    if (!closestPulse(tempos.at(slot), 0)) {
      current = 0;
      continue;
    }
    int best = slot;
    if (current > 0) {
      double score = 1e9;
      for (int j = slot; j < order.size(); ++j) {
        const auto pulse = closestPulse(tempos.at(order.at(j)), current);
        if (pulse > 0 && std::abs(pulse - current) < score) {
          score = std::abs(pulse - current);
          best = j;
        }
      }
    }
    order.swapItemsAt(slot, best);
    current = tempos.at(order.at(slot));
  }
  return order;
}

} // namespace playlist_selection
