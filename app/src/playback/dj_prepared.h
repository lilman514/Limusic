// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <cmath>
#include <cstring>

namespace djbeat {
// Rendered audio lives only in the session. Never put it in a track map,
// which also travels through QML, history and exported sets.
struct Prepared {
  QString from, to, quality;
  int intensity = 50, round = 0;
  double outgoingDuration = 0., incomingDuration = 0.;
  QJsonObject header;
  QByteArray pcm;
};
using Plans = QHash<QString, Prepared>;
inline QString planKey(const QString &from, const QString &to) { return from + '\n' + to; }

struct Selection {
  bool requireStems = false;
  Plans plans;
  QSet<QString> tried;
};

inline bool validRender(const QJsonObject &header, const QByteArray &pcm, double outgoingDuration,
                        double incomingDuration) {
  const double start = header["outgoingStart"].toDouble(-1.);
  const double cue = header["incomingCue"].toDouble(-1.);
  const double length = header["duration"].toDouble(-1.);
  if (!(length > 0. && length <= 30. && start >= 0. && start < outgoingDuration &&
        cue >= 0. && cue + length < incomingDuration) ||
      header["rate"].toInt() != 48000 || header["incomingRate"].toInt() != 48000 ||
      pcm.isEmpty() || pcm.size() != header["bytes"].toInteger(-1) ||
      pcm.size() != qRound64(length * 48000.) * 8) return false;
  for (qsizetype i = 0; i < pcm.size(); i += sizeof(float)) {
    float sample;
    std::memcpy(&sample, pcm.constData() + i, sizeof(sample));
    if (!std::isfinite(sample) || std::abs(sample) > 1.f) return false;
  }
  return true;
}
} // namespace djbeat
