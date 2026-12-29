// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QSettings>
#include <QVariantMap>

namespace djratings {
inline QVariantMap readRatings(const QSettings &settings, const QString &group) {
  QVariantMap ratings;
  const auto binary = settings.value(group + "ratings").toMap();
  for (auto it = binary.cbegin(); it != binary.cend(); ++it) {
    const int vote = it->toInt();
    if (it->typeId() == QMetaType::Int && (vote == -1 || vote == 1))
      ratings.insert(it.key(), 3 + vote);
  }
  const auto stars = settings.value(group + "ratings5").toMap();
  for (auto it = stars.cbegin(); it != stars.cend(); ++it) {
    const int vote = it->toInt();
    if (it->typeId() == QMetaType::Int && vote >= 1 && vote <= 5)
      ratings.insert(it.key(), vote);
  }
  return ratings;
}

inline bool isFactor(const QString &factor) {
  return factor == "timing" || factor == "energy" || factor == "vocals" || factor == "blend";
}

inline QVariantMap readFactors(const QString &group, const QString &key) {
  if (group.isEmpty()) return {};
  const auto details = QSettings().value(group + "ratingDetails").toMap();
  const auto saved = details.value(key).toMap().value("factors").toMap();
  QVariantMap factors;
  for (auto it = saved.cbegin(); it != saved.cend(); ++it) {
    if (isFactor(it.key()) && it->typeId() == QMetaType::Int && it->toInt() >= 1 && it->toInt() <= 5)
      factors.insert(it.key(), it.value());
  }
  return factors;
}

inline void saveRatings(const QString &group, const QVariantMap &ratings) {
  QSettings settings;
  settings.setValue(group + "ratings5", ratings);
  // Keep binary readers working without turning a neutral score into a preference.
  QVariantMap binary;
  for (auto it = ratings.cbegin(); it != ratings.cend(); ++it) {
    const int score = it->toInt();
    if (score != 3) binary.insert(it.key(), score > 3 ? 1 : -1);
  }
  settings.setValue(group + "ratings", binary);
}

inline void saveDetails(const QString &group, const QString &key, const QVariantMap &transition, bool overall) {
  QSettings settings;
  // Attach evidence only to the render the listener rated. A replay or
  // another background plan must never relabel earlier feedback.
  auto details = settings.value(group + "ratingDetails").toMap();
  if (!transition.value("vote").toInt() && transition.value("factors").toMap().isEmpty()) {
    details.remove(key);
  } else {
    QVariantMap record;
    for (const auto *field : {"id", "completedAtMs", "vote", "factors", "method", "duration", "overlapSeconds",
                              "longestOverlap", "playlist", "refinementPass", "hybrid", "vocalShift",
                              "remixOutgoing", "remixFrom", "remixTo", "tradePart", "tradeFrom", "tradeTo",
                              "interludeFrom", "interludeTo", "interludeBeats", "loopBeats"})
      if (transition.contains(field)) record.insert(field, transition.value(field));
    // A factor edit on a replay must not assign an inherited star vote to the new method.
    if (record.value("vote").toInt()) {
      const auto source = overall ? transition : details.value(key).toMap();
      record.insert("voteMethod", source.value("voteMethod", source.value("method")).toString());
    }
    details.insert(key, record);
  }
  settings.setValue(group + "ratingDetails", details);
}
} // namespace djratings
