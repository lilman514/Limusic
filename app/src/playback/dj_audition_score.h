// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "adaptive_mix/mix_comparison.h"
#include "dj_beat_order.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QDir>

namespace djbeat {
inline bool canSeparate() {
  const auto root = qEnvironmentVariable("LIMUSIC_STEMS_DIR", QCoreApplication::applicationDirPath() + "/dj-stems");
#ifdef Q_OS_WIN
  const auto python = root + "/env/Scripts/python.exe";
#else
  const auto python = root + "/env/bin/python";
#endif
  return QDir::isAbsolutePath(root) && QFileInfo(python).isFile() &&
         QFileInfo(root + "/separate.py").isFile() && QFileInfo(root + "/umxhq").isDir();
}

// A rejected render has an error header and no audio payload. It only
// rules out one treatment, so the other finalists can still be heard.
inline bool auditionReply(const QJsonObject &result) {
  return result["bytes"].toInt(-1) == 0 ||
      (!result.contains("bytes") && !result["error"].toString().isEmpty());
}

// Ask the playback scheduler for the same alternate, loop and phrase
// requests it would make with the current winner still in place.
inline QJsonObject auditionRequest(const QJsonObject &base, const QJsonObject &best, int round) {
  if (!round) {
    auto quick = base;
    quick.insert("refinePass", 0);
    return quick;
  }
  mixcomparison::Auditions search;
  search.round = round - 1;
  return search.next(base, best, round, 0.);
}

inline double arrangementScore(const QJsonObject &deep) {
  const double beats = deep["lockedRun"].toDouble() * deep["targetBpm"].toDouble() / 60.;
  const auto method = deep["mixMethod"].toString();
  const bool arrangement = mixcomparison::staged(deep) || method == "live_remix" ||
      method == "percussion_relay" || method == "melody_swap" || deep["hybrid"].toBool();
  const auto sustained = std::clamp(beats / 12., 0., 1.);
  if (deep["energyFit"].toDouble() < .45) return .28;
  if (!arrangement || beats < 4.) return .30 + .38 * sustained;
  return .59 + .26 * sustained + .15 * std::clamp(deep["stemAffinity"].toDouble(), 0., 1.);
}

inline bool confirmedStem(const QJsonObject &render) {
  return render["earlyBeatmatch"].toBool() && !render["mixVeto"].toBool() &&
         render.contains("stemMs") && mixcomparison::separatedParts(render) &&
         arrangementScore(render) >= .70;
}

// Compare the same quick and refined plans as the player. Merely running the
// separator does not establish that its parts were mixed or were audible.
inline double evidence(const QJsonObject &quick, const QJsonObject &deep) {
  if (!quick["earlyBeatmatch"].toBool() || deep.contains("error") || !deep.contains("stemMs")) return -1.;
  if (!mixcomparison::rejection(quick, deep, 0.).isEmpty() || !mixcomparison::separatedParts(deep)) return .33;
  return arrangementScore(deep);
}
} // namespace djbeat
