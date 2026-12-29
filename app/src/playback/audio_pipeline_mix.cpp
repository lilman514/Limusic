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
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR
 * A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
 * details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with Orchard. If not, see <https://www.gnu.org/licenses/>.
 */

#include "audio_pipeline.h"

#include <QDebug>
#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr int kSearch = 1920; // 40 ms either side of the fingerprint cue.
constexpr int kWindow = 1152;
constexpr int kFrames = kSearch + kWindow;

struct Alignment {
  int lag{0};
  float correlation{0};
};

// Positive lag means the incoming decoder is behind the current song.
Alignment align(const float *song, const float *video) {
  std::array<float, kFrames> a, b;
  for (int i = 0; i < kFrames; ++i) {
    a[i] = song[2 * i] + song[2 * i + 1];
    b[i] = video[2 * i] + video[2 * i + 1];
  }
  Alignment best;
  for (int lag = -kSearch; lag <= kSearch; ++lag) {
    const float *out = a.data() + std::max(0, -lag);
    const float *in = b.data() + std::max(0, lag);
    float aa = 0, ab = 0, bb = 0;
    for (int i = 0; i < kWindow; ++i) {
      aa += out[i] * out[i];
      bb += in[i] * in[i];
      ab += out[i] * in[i];
    }
    if (aa < 1e-4f || bb < 1e-4f)
      continue;
    const float score = ab / std::sqrt(aa * bb);
    if (score > best.correlation)
      best = {lag, std::min(1.f, score)};
  }
  return best.correlation >= 0.60f ? best : Alignment{};
}
} // namespace

void AudioPipeline::mixCrossfadePending() {
  if (!m_crossfadeActive || !m_crossfadeEngine || m_crossfadeFramesTotal <= 0)
    return;
  // Do not exhaust the sink's 150 ms cushion if one decoder stalls mid-blend.
  constexpr qint64 limit = kSampleRate * 110 / 1000 * kFrameBytes;
  if (m_soundtrack && m_crossfadeOutgoingPending.size() - m_crossfadeIncomingPending.size() > limit) {
    m_pending.append(m_crossfadeOutgoingPending);
    m_crossfadeOutgoingPending.clear();
    m_crossfadeIncomingPending.clear();
    m_aligned = false;
    m_crossfadeFramesMixed = 0;
    return;
  }
  if (m_soundtrack && m_crossfadeIncomingPending.size() - m_crossfadeOutgoingPending.size() > limit) {
    completeCrossfade();
    return;
  }
  if (m_soundtrack && !m_aligned) {
    if (m_crossfadeOutgoingPending.size() < kFrames * kFrameBytes ||
        m_crossfadeIncomingPending.size() < kFrames * kFrameBytes)
      return;
    const auto match = align(reinterpret_cast<const float *>(m_crossfadeOutgoingPending.constData()),
                             reinterpret_cast<const float *>(m_crossfadeIncomingPending.constData()));
    if (match.lag < 0) {
      m_pending.append(m_crossfadeOutgoingPending.constData(), -match.lag * kFrameBytes);
      m_crossfadeOutgoingPending.remove(0, -match.lag * kFrameBytes);
    } else if (match.lag > 0) {
      m_crossfadeIncomingPending.remove(0, match.lag * kFrameBytes);
    }
    m_aligned = true;
    m_correlation = match.correlation;
    if (m_correlation == 0)
      m_crossfadeFramesTotal = std::min<qint64>(m_crossfadeFramesTotal, kSampleRate * 120 / 1000);
    if (m_timing)
      qInfo() << "Soundtrack blend (lag, correlation, frames)" << match.lag << m_correlation << m_crossfadeFramesTotal;
  }
  const qint64 availableFrames = std::min(
      static_cast<qint64>(m_crossfadeOutgoingPending.size() / kFrameBytes),
      static_cast<qint64>(m_crossfadeIncomingPending.size() / kFrameBytes));
  const qint64 framesLeft = m_crossfadeFramesTotal - m_crossfadeFramesMixed;
  const qint64 frames = std::min(availableFrames, framesLeft);
  if (frames <= 0)
    return;

  QByteArray mixed(static_cast<qsizetype>(frames * kFrameBytes), Qt::Uninitialized);
  const auto *out = reinterpret_cast<const float *>(m_crossfadeOutgoingPending.constData());
  const auto *in = reinterpret_cast<const float *>(m_crossfadeIncomingPending.constData());
  auto *dst = reinterpret_cast<float *>(mixed.data());
  constexpr double halfPi = 1.57079632679489661923;
  for (qint64 frame = 0; frame < frames; ++frame) {
    const double progress = std::clamp(
        static_cast<double>(m_crossfadeFramesMixed + frame + 1) /
            static_cast<double>(m_crossfadeFramesTotal),
        0.0, 1.0);
    float outgoingGain = static_cast<float>(std::cos(progress * halfPi));
    float incomingGain = static_cast<float>(std::sin(progress * halfPi));
    if (m_soundtrack) {
      // Identical waveforms sum coherently. Normalize their shared energy.
      const float scale = 1.f / std::sqrt(1.f + 2.f * m_correlation * outgoingGain * incomingGain);
      outgoingGain *= scale;
      incomingGain *= scale;
    }
    for (int channel = 0; channel < kChannels; ++channel) {
      const qint64 sample = frame * kChannels + channel;
      dst[sample] = out[sample] * outgoingGain + in[sample] * incomingGain;
    }
  }

  const qsizetype consumed = static_cast<qsizetype>(frames * kFrameBytes);
  m_crossfadeOutgoingPending.remove(0, consumed);
  m_crossfadeIncomingPending.remove(0, consumed);
  m_crossfadeFramesMixed += frames;
  m_pending.append(mixed);
  emit crossfadeProgressChanged(
      m_mixSerial, std::clamp(static_cast<double>(m_crossfadeFramesMixed) /
                                  static_cast<double>(m_crossfadeFramesTotal),
                              0.0, 1.0));

  if (m_crossfadeFramesMixed < m_crossfadeFramesTotal)
    return;

  completeCrossfade();
}
