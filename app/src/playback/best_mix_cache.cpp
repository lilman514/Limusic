// SPDX-License-Identifier: AGPL-3.0-or-later
#include "best_mix_controller.h"
#include "dj_beat_order.h"
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QJsonDocument>
#include <QTimer>
#include <QUrl>
#include <numeric>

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
  const QJsonObject request{{"djBatch", rows}, {"intensity", m_intensity}, {"fadeSeconds", 6},
                            {"houseGrooves", true}, {"energyFit", true}};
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
    if (link.at(0).toInt(-1) == 0 && djbeat::viable(link, clocks, count)) {
      opening = true;
      break;
    }
  }
  m_completed = measured.size();
  if (!opening && (downloading() || m_files.size() > m_submitted.size())) {
    emit changed();
    pump();
    return;
  }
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
    // Live sessions retain recommendation rank. The player follows only verified links.
    QList<int> ranked(count);
    std::iota(ranked.begin(), ranked.end(), 0);
    publish(ranked);
  }
}

void BestMixController::fail(const QString &message) {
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
