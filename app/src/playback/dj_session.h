// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "dj_prepared.h"
#include <QSet>
#include <QVariantList>
#include <QVariantMap>

class AuthManager;

struct DjSession {
  bool active{false};
  bool discover{false};
  bool frozen{false};
  bool requireStems{false};
  djbeat::Plans prepared;
  QSet<QString> stemTried, stemPending;
  bool savedShuffle{false};
  QString savedRepeat;
  QString settingsGroup;
  QVariantMap votes, edges;
  QVariantMap pending, transition;
  QVariantMap refillContext;
  QVariantList pool;
  QSet<QString> seen;
  int request{0};
  QString mixAnchor, status, retriedPair;
  struct ScanSettings {
    QString quality;
    int intensity{};
    bool matches(const QString &q, int i) const { return quality == q && intensity == i; }
  } scanSettings;
  struct Contender {
    QVariantMap song;
    QString anchor;
    ScanSettings settings;
    double score{};
    bool remix{}, comparing{};
    djbeat::Prepared plan;
  } contender;
  bool backgroundRetry{false};
  QVariantList standby;
  QSet<QString> rejected;
  int round{0}, retry{0}, misses{0}, breadth{0}, anchorFailures{0};
  QSet<QString> checked;
  QVariantList reserve;
  bool waitingForEnd{false};

  void clearTrials() {
    stemTried.clear();
    stemPending.clear();
  }

  void recycleContender() {
    if (!contender.song.isEmpty()) pool.prepend(contender.song);
    contender = {};
  }

  int sampleSize() const {
    constexpr int sizes[]{8, 12, 18, 26, 34};
    return sizes[breadth];
  }

  void open(const QString &profile);
  QVariantMap choose(const QVariantList &recent) const;
  QVariantList sequence(const QVariantMap &first) const;
  void complete(const AuthManager *auth = nullptr);
  bool resetFeedback() {
    pending.clear();
    if (transition.isEmpty()) return false;
    transition.clear();
    return true;
  }
  bool avoidStemExchange(const AuthManager *auth, const QString &pair) const;
  bool rate(int vote);
  bool rateFactor(const QString &transitionId, const QString &factor, int score);
};
