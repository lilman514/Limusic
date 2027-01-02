// SPDX-License-Identifier: AGPL-3.0-or-later
#include "best_mix_controller.h"
#include "dj_audition_score.h"
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QJsonDocument>
#include <QTimer>
#include <QUrl>
#include <numeric>
#include <utility>

void BestMixController::closeWorker() {
  m_scanning = false;
  m_output.clear();
  if (!m_worker) return;
  auto *worker = m_worker.data();
  m_worker = nullptr;
  worker->disconnect(this);
  if (worker->state() != QProcess::NotRunning) worker->kill();
  worker->deleteLater();
}

void BestMixController::scan() {
  QJsonArray rows;
  m_submitted.clear();
  for (const auto &value : QVariantList{m_current} + m_snapshot) {
    const auto track = value.toMap();
    const auto id = track.value("id").toString();
    const auto path = m_files.value(id);
    if (path.isEmpty()) {
      rows.append(QJsonValue::Null);
      continue;
    }
    m_submitted.insert(id);
    rows.append(QJsonObject{{"djScanUrl", QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded)},
                            {"duration", seconds(track)}});
  }
  send({{"djBatch", rows}, {"intensity", m_intensity}, {"fadeSeconds", 6},
        {"houseGrooves", true}, {"energyFit", true}, {"remixFit", !m_fullQueue}});
}

void BestMixController::send(const QJsonObject &request) {
  m_scanning = true;
  const auto pass = ++m_pass;
  if (!m_worker) {
    auto *worker = new QProcess(this);
    m_worker = worker;
    worker->setStandardErrorFile(QProcess::nullDevice());
    connect(worker, &QProcess::readyReadStandardOutput, this, &BestMixController::readResult);
    const auto stopped = [this, worker] {
      if (m_worker != worker) return;
      const bool interrupted = m_scanning;
      closeWorker();
      if (interrupted) fail(tr("Auto Mix analysis stopped unexpectedly."));
    };
    connect(worker, &QProcess::errorOccurred, this, stopped);
    connect(worker, &QProcess::finished, this, stopped);
    QString name = QStringLiteral("limusic-mix-preview");
#ifdef Q_OS_WIN
    name.append(".exe");
#endif
    worker->start(QDir(QCoreApplication::applicationDirPath()).filePath(name), {});
  }
  if (!m_worker) return;
  const auto line = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
  if (m_worker->write(line) != line.size()) {
    fail(tr("Could not send the queue to Auto Mix."));
    return;
  }
  QTimer::singleShot(120000, this, [this, pass] {
    if (m_scanning && m_pass == pass) fail(tr("Auto Mix timed out while checking the queue."));
  });
  emit changed();
}

void BestMixController::readResult() {
  if (!m_worker || !m_scanning) return;
  m_output += m_worker->readAllStandardOutput();
  if (m_output.size() > 1024 * 1024) {
    fail(tr("Auto Mix returned an oversized analysis."));
    return;
  }
  if (!m_output.endsWith('\n')) return;
  const auto result = QJsonDocument::fromJson(m_output).object();
  m_output.clear();
  if (auditioning() && result.value("bytes").toInt(-1) == 0) {
    m_scanning = false;
    return assess(result);
  }
  if (result.contains("error") || result.value("bytes").toInt(-1) != 0 ||
      !result.value("pairs").isArray() || !result.value("measured").isArray() ||
      result.value("clocks").toArray().size() != m_snapshot.size() + 1) {
    fail(tr("Auto Mix could not analyze this queue."));
    return;
  }
  m_scanning = false;
  receive(result);
}

void BestMixController::receive(const QJsonObject &batch) {
  const auto clocks = batch.value("clocks").toArray();
  const auto pairs = batch.value("pairs").toArray();
  const auto measured = batch.value("measured").toArray();
  const int count = int(m_snapshot.size());
  bool opening = false;
  for (const auto &item : pairs) {
    const auto link = item.toArray();
    const int from = link.at(0).toInt(-1);
    if (djbeat::viable(link, clocks, count) && (!from || (m_search == Search::Collection &&
        m_snapshot.at(from-1).toMap().value("djSource") == m_current.value("djSource")))) {
      opening = true;
      break;
    }
  }
  m_completed = measured.size();
  const bool pending = downloading() || m_files.size() > m_submitted.size();
  const int sample = m_search == Search::Buffered ? 9 : 13;
  if (!m_enough && pending && (!opening || (m_search != Search::Quick && measured.size() < sample))) {
    if (opening) {
      if (m_partial.isEmpty()) {
        const auto version = m_revision;
        QTimer::singleShot(5500, this, [this, version] {
          if (version != m_revision || !m_busy || m_partial.isEmpty()) return;
          if (m_scanning) m_enough = true;
          else finishSearch();
        });
      }
      m_partial = batch;
      m_partialIds = m_submitted;
    }
    emit changed();
    pump();
    return;
  }
  m_partial = {};
  m_partialIds.clear();
  m_clocks = clocks;
  m_pairs = pairs;
  for (const auto &item : measured) {
    const int index = item.toInt(-1);
    if (index >= 0 && index <= count) m_measured.insert(index);
  }
  QStringList ids{anchorId()};
  for (int i = 0; i < count; ++i) {
    const auto &song = m_snapshot.at(i);
    const auto id = song.toMap().value("id").toString();
    ids.append(id);
    if (!m_submitted.contains(id) && (m_waiting.contains(id) || m_files.contains(id))) m_deferred.append(song);
    const double bpm = clocks.at(i + 1).toArray().at(0).toDouble();
    if (djMeasured(i + 1) && bpm > 0) m_tempos.insert(id, bpm);
  }
  qInfo() << "Playback: Auto Mix scan | measured" << m_measured.size()
          << "| links" << pairs.size() << "| deferred" << m_deferred.size()
          << "| queue order" << m_orderQueue;
  if (m_fullQueue) {
    const auto ordered = djbeat::reorder(ids, pairs, clocks, measured);
    if (ordered.matches == 0) {
      fail(tr("No matching transitions found. Your queue order is unchanged."));
      return;
    }
    publish(ordered.order);
  } else {
    abandonDownloads();
    m_durations = batch.value("durations").toArray();
    compareFinalists();
  }
}

void BestMixController::finishSearch() {
  if (!m_busy || m_fullQueue) return;
  if (m_scanning) closeWorker();
  if (auditioning()) return publishSearch();
  if (m_partial.isEmpty()) return cancel();
  m_submitted = std::exchange(m_partialIds, {});
  m_enough = true;
  receive(std::exchange(m_partial, {}));
}

void BestMixController::publishSearch() {
  m_finalists.clear();
  QList<int> ranked(m_snapshot.size());
  std::iota(ranked.begin(), ranked.end(), 0);
  publish(ranked);
}

void BestMixController::compareFinalists() {
  if (m_search == Search::Quick || !djbeat::canSeparate()) return publishSearch();
  const int count = int(m_snapshot.size());
  if (m_durations.size() != count + 1) return publishSearch();
  QList<std::pair<double, int>> choices;
  for (int n = 0; n < m_pairs.size(); ++n) {
    const auto edge = m_pairs.at(n).toArray();
    if (edge.size() != 11 || !djbeat::viable(edge, m_clocks, count)) continue;
    const int from = edge.at(0).toInt(), to = edge.at(1).toInt();
    if (from && (m_search != Search::Collection ||
        m_snapshot.at(from-1).toMap().value("djSource") != m_current.value("djSource"))) continue;
    if (!djMeasured(from) || !djMeasured(to) || m_durations.at(from).toDouble() < 45.) continue;
    choices.append({-djbeat::openingQuality(edge, count), n});
  }
  if (choices.size() < 2) return publishSearch();
  std::sort(choices.begin(), choices.end());
  for (int i = 0; i < 2; ++i) m_finalists.append(Finalist{choices.at(i).second, {}, {}});
  const auto version = m_revision;
  QTimer::singleShot(30000, this, [this, version] {
    if (version == m_revision && m_busy && auditioning()) finishSearch();
  });
  nextAudition();
}

void BestMixController::nextAudition() {
  if (m_finalists.isEmpty()) return publishSearch();
  const auto &trial = m_finalists.first();
  const auto edge = m_pairs.at(trial.index).toArray();
  const int from = edge.at(0).toInt(), to = edge.at(1).toInt();
  const auto left = from ? m_snapshot.at(from-1).toMap() : m_current;
  const auto right = m_snapshot.at(to-1).toMap();
  const auto local = [this](const QVariantMap &track) {
    return QUrl::fromLocalFile(m_files.value(track.value("id").toString())).toString(QUrl::FullyEncoded);
  };
  QJsonObject request{{"assessmentOnly", true}, {"outgoingUrl", local(left)}, {"incomingUrl", local(right)},
                      {"outgoingDuration", m_durations.at(from)}, {"incomingDuration", m_durations.at(to)},
                      {"intensity", m_intensity}, {"fadeSeconds", 6}, {"style", "dj"}, {"position", 0.},
                      {"refinePass", trial.alternate ? 2 : trial.quick.isEmpty() ? 0 : 1}};
  if (trial.alternate) request.insert("extendSection", true);
  send(request);
}

void BestMixController::assess(const QJsonObject &result) {
  if (m_finalists.first().quick.isEmpty() && result["earlyBeatmatch"].toBool()) {
    m_finalists.first().quick = result;
    return nextAudition();
  }
  auto trial = m_finalists.takeFirst();
  const auto &base = trial.accepted.isEmpty() ? trial.quick : trial.accepted;
  const double score = djbeat::evidence(base, result);
  if (score >= 0.) {
    auto edge = m_pairs.at(trial.index).toArray();
    if (edge.size() == 11) edge.append(score);
    else edge[11] = std::max(score, edge.at(11).toDouble());
    m_pairs[trial.index] = edge;
    qInfo() << "Playback: Auto Mix audition | from" << edge.at(0).toInt() << "| to" << edge.at(1).toInt()
            << "| method" << result["mixMethod"].toString() << "| locked seconds" << result["lockedRun"].toDouble()
            << "| alternate" << trial.alternate << "| score" << score;
    // Give both songs a first turn before spending spare time on another phrase.
    if (!trial.alternate && score < .5 && mixcomparison::separatedParts(result)) {
      if (mixcomparison::rejection(trial.quick, result, 0.).isEmpty()) trial.accepted = result;
      trial.alternate = true;
      m_finalists.append(trial);
    }
  }
  nextAudition();
}

void BestMixController::fail(const QString &message) {
  if (auditioning() || !m_partial.isEmpty()) {
    closeWorker();
    return finishSearch();
  }
  m_error = message;
  cancel();
  trimCache();
}

void BestMixController::publish(const QList<int> &order) {
  if (!m_busy) return;
  abandonDownloads();
  m_completed = m_total;
  m_busy = false;
  const auto snapshot = m_snapshot;
  const auto revision = m_revision;
  trimCache();
  emit changed();
  if (revision == m_revision) emit orderReady(snapshot, order);
}
