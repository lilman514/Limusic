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

#include "soundtrack_match.h"

#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace soundtrack {
namespace {
constexpr int kRate = 25;
constexpr int kFrame = 8000 / kRate;

// Differences between successive low-pass filters separate bass from transients.
// The filter state runs across frame boundaries, independent of sample alignment.
Bands measure(const char *bytes, Bands &state) {
  constexpr float rates[] = {0.0609f, 0.1181f, 0.2222f, 0.3951f, 0.6341f, 0.8661f};
  Bands levels{};
  for (int i = 0; i < kFrame; ++i) {
    const float sample = qFromLittleEndian<qint16>(bytes + 2 * i);
    float last = 0;
    for (size_t b = 0; b < std::size(rates); ++b) {
      state[b] += rates[b] * (sample - state[b]);
      const float delta = state[b] - last;
      levels[b] += delta * delta;
      last = state[b];
    }
    levels.back() += (sample - last) * (sample - last);
  }
  for (float &level : levels)
    level = std::log(64.f + level / kFrame);
  return levels;
}
} // namespace

Print analyze(QByteArrayView bytes) {
  Print result;
  Bands state{};
  result.reserve(bytes.size() / (2 * kFrame));
  while (bytes.size() >= 2 * kFrame) {
    result.push_back(measure(bytes.data(), state));
    bytes = bytes.sliced(2 * kFrame);
  }
  return result;
}

Match locate(const Print &from, const Print &to, double position) {
  if (!std::isfinite(position) || position < 0 || position >= double(from.size()) / kRate)
    return {position, 0};
  const int at = int(position * kRate);
  const int size = int(from.size());
  const int target = int(to.size());
  const Match unchanged{position, 0};
  if (at < 0 || at >= size || size < 5 * kRate || target < 5 * kRate)
    return unchanged;
  const int n = std::min({8 * kRate, size, target});
  const int start = std::clamp(at - n / 2, 0, size - n);
  // Subtract each band's mean to tolerate volume, EQ and encoding differences.
  Bands means{};
  for (int i = 0; i < n; ++i)
    for (size_t b = 0; b < means.size(); ++b)
      means[b] += from[start + i][b] / n;
  Print query(n);
  double power = 0;
  for (int i = 0; i < n; ++i) {
    for (size_t b = 0; b < means.size(); ++b) {
      const float v = from[start + i][b] - means[b];
      query[i][b] = v;
      power += v * v;
    }
  }
  if (power < 0.2 * n * means.size())
    return unchanged;

  std::array<double, 7> sums{};
  double squares = 0;
  auto add = [&](const Bands &frame, int sign) {
    for (size_t b = 0; b < sums.size(); ++b) {
      sums[b] += sign * frame[b];
      squares += sign * double(frame[b]) * frame[b];
    }
  };
  for (int i = 0; i < n; ++i)
    add(to[i], 1);
  std::vector<double> scores(target - n + 1);
  for (int j = 0; j <= target - n; ++j) {
    if (j) {
      add(to[j - 1], -1);
      add(to[j + n - 1], 1);
    }
    double variance = squares;
    for (double sum : sums)
      variance -= sum * sum / n;
    if (variance < 0.2 * n * means.size())
      continue;
    double dot = 0;
    for (int i = 0; i < n; ++i) {
      float frame = 0;
      for (size_t b = 0; b < sums.size(); ++b)
        frame += query[i][b] * to[j + i][b];
      dot += frame;
    }
    scores[j] = dot / std::sqrt(power * variance);
  }

  const auto best = std::max_element(scores.begin(), scores.end());
  if (*best < 0.74)
    return unchanged;
  int pick = int(best - scores.begin());
  // Prefer the first equally convincing chorus, but keep the peak within that passage.
  for (int i = 0; i < pick - kRate; ++i) {
    if (scores[i] >= std::max(0.84, *best - 0.025) &&
        (!i || scores[i] >= scores[i - 1]) && scores[i] >= scores[i + 1]) {
      pick = i;
      break;
    }
  }
  return {position + double(pick - start) / kRate, scores[pick]};
}
} // namespace soundtrack
