// SPDX-License-Identifier: AGPL-3.0-or-later
#include "best_mix_controller.h"
#include "dj_audition_score.h"
#include "dj_session.h"
#include "adaptive_mix/adaptive_mix_diagram.h"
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
  m_response = {};
  m_payloadBytes = -1;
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
    if (m_worker != worker) return;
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
  // The binary payload can contain newlines and can start in the same read as the header.
  constexpr qint64 maxHeader = 1024 * 1024;
  constexpr qint64 maxAudio = 30 * 48000 * 8;
  if (m_payloadBytes < 0) {
    const auto offset = m_output.size();
    m_output += m_worker->read(std::min(maxHeader + 1 - offset, m_worker->bytesAvailable()));
    const auto newline = m_output.indexOf('\n', offset);
    if (newline < 0) {
      if (m_output.size() > maxHeader) fail(tr("Auto Mix returned an oversized analysis."));
      return;
    }
    m_response = QJsonDocument::fromJson(m_output.left(newline)).object();
    // Keep the samples aligned even when a header ends on an odd byte.
    m_output = QByteArray(m_output.constData() + newline + 1, m_output.size() - newline - 1);
    m_payloadBytes = m_response.value("bytes").toInteger(-1);
    const bool rejected = m_response.contains("error");
    if (auditioning() && rejected && djbeat::auditionReply(m_response)) m_payloadBytes = 0;
    if (m_payloadBytes < 0 || m_payloadBytes % 8 || m_payloadBytes > maxAudio ||
        (m_payloadBytes && (!auditioning() || rejected)) ||
        (auditioning() && !rejected && !m_payloadBytes)) {
      return fail(tr("Auto Mix returned an invalid audio size."));
    }
    m_output.reserve(m_payloadBytes);
  }
  const qint64 left = m_payloadBytes - m_output.size();
  const auto available = m_worker->bytesAvailable();
  if (available > left) return fail(tr("Auto Mix returned unexpected audio."));
  if (available) m_output += m_worker->read(available);
  if (m_output.size() < m_payloadBytes) return;
  m_scanning = false;
  m_payloadBytes = -1;
  const auto result = std::exchange(m_response, {});
  const auto pcm = std::exchange(m_output, {});
  if (auditioning()) return assess(result, pcm);
  if (result.contains("error") || !result.value("pairs").isArray() || !result.value("measured").isArray() ||
      result.value("clocks").toArray().size() != m_snapshot.size() + 1)
    return fail(tr("Auto Mix could not analyze this queue."));
  receive(result);
}

QString BestMixController::djId(int index) const {
  return index ? m_snapshot.at(index - 1).toMap().value("id").toString() : anchorId();
}

void BestMixController::receive(const QJsonObject &batch) {
  const auto clocks = batch.value("clocks").toArray();
  auto pairs = batch.value("pairs").toArray();
  const auto measured = batch.value("measured").toArray();
  const int count = int(m_snapshot.size());
  if (!m_fullQueue && !m_skipped.isEmpty()) {
    QJsonArray remaining;
    for (const auto &item : std::as_const(pairs)) {
      const auto edge = item.toArray();
      if (!djbeat::viable(edge, clocks, count)) continue;
      const auto key = djbeat::planKey(djId(edge.at(0).toInt()), djId(edge.at(1).toInt()));
      if (!m_skipped.contains(key)) remaining.append(item);
    }
    pairs = remaining;
  }
  int openings = 0;
  for (const auto &item : pairs) {
    const auto link = item.toArray();
    const int from = link.at(0).toInt(-1);
    if (djbeat::viable(link, clocks, count) && (!from || (m_search == Search::Collection &&
        m_snapshot.at(from-1).toMap().value("djSource") == m_current.value("djSource")))) {
      if (++openings == 3) break;
    }
  }
  m_completed = measured.size();
  const bool pending = downloading() || m_files.size() > m_submitted.size();
  const int sample = m_search == Search::Buffered ? 9 : 13;
  const bool compare = m_search != Search::Quick && (measured.size() < sample || openings < 3);
  if (!m_enough && pending && (!openings || compare)) {
    if (openings) {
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
  if (choices.isEmpty()) return publishSearch();
  std::sort(choices.begin(), choices.end());
  // Audition the proposed route first. Otherwise the highest individual
  // scores can all land on the same song with no onward transition.
  QList<int> ranked(count), openers;
  std::iota(ranked.begin(), ranked.end(), 0);
  for (const auto &choice : choices) {
    const int from = m_pairs.at(choice.second).toArray().at(0).toInt();
    if (!openers.contains(from)) openers.append(from);
  }
  const int horizon = m_search == Search::Buffered ? 1 : 6;
  const auto route = djbeat::opening(ranked, m_pairs, m_clocks, horizon, openers);
  if (route.matches) {
    const auto first = std::find_if(choices.begin(), choices.end(), [&](const auto &choice) {
      const auto edge = m_pairs.at(choice.second).toArray();
      return edge.at(0).toInt() == route.order.at(0) && edge.at(1).toInt() == route.order.at(1);
    });
    if (first != choices.end()) std::rotate(choices.begin(), first, first + 1);
  }
  QSet<QString> selected;
  for (const auto &choice : choices) {
    const auto edge = m_pairs.at(choice.second).toArray();
    const auto key = djbeat::planKey(djId(edge.at(0).toInt()), djId(edge.at(1).toInt()));
    if (selected.contains(key)) continue;
    selected.insert(key);
    m_finalists.append(Finalist{choice.second, {}});
    if (m_finalists.size() == 3) break;
  }
  const auto version = m_revision;
  // Leave time for a second separation when a buffered candidate falls short.
  const int budget = m_search == Search::Buffered ? 45000 : 65000;
  QTimer::singleShot(budget, this, [this, version] {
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
  QJsonObject request{{"outgoingUrl", local(left)}, {"incomingUrl", local(right)},
                      {"outgoingDuration", m_durations.at(from)}, {"incomingDuration", m_durations.at(to)},
                      {"intensity", m_intensity}, {"fadeSeconds", 6}, {"style", "dj"}, {"position", 0.}};
  const auto pair = djbeat::planKey(djId(from), djId(to));
  if (DjSession{}.avoidStemExchange(m_auth, pair)) request.insert("avoidStemExchange", true);
  send(djbeat::auditionRequest(request, trial.best, trial.round));
}

void BestMixController::assess(const QJsonObject &result, const QByteArray &pcm) {
  auto trial = m_finalists.takeFirst();
  auto edge = m_pairs.at(trial.index).toArray();
  const int from = edge.at(0).toInt(), to = edge.at(1).toInt();
  const auto key = djbeat::planKey(djId(from), djId(to));
  const auto outgoing = m_durations.at(from).toDouble(), incoming = m_durations.at(to).toDouble();
  const bool valid = !result.contains("error") && result["refinePass"].toInt(-1) == trial.round &&
      djbeat::validRender(result, pcm, outgoing, incoming) &&
      !readMixDiagram(result, result["duration"].toDouble(), incoming).isEmpty();
  if (!trial.round) {
    if (valid && result["earlyBeatmatch"].toBool()) {
      trial.best = result;
      trial.round = 1;
      m_finalists.prepend(std::move(trial));
    } else {
      m_tried.insert(key);
    }
    return nextAudition();
  }
  const auto reason = valid ? mixcomparison::rejection(trial.best, result, 0.) :
                        result["error"].toString("invalid comparison");
  if (valid && edge.size() == 11) edge.append(0.);
  if (valid && reason.isEmpty()) {
    edge[11] = std::max(0., djbeat::evidence(trial.best, result));
    trial.best = result;
  }
  m_pairs[trial.index] = edge;
  qInfo() << "Playback: Auto Mix audition | from" << edge.at(0).toInt() << "| to" << edge.at(1).toInt()
          << "| round" << trial.round << "| tried" << result["mixMethod"].toString()
          << "| result" << reason << "| best" << trial.best["mixMethod"].toString()
          << "| locked seconds" << trial.best["lockedRun"].toDouble()
          << "| loop beats" << trial.best["loopBeats"].toInt() << "| score" << edge.at(11).toDouble();
  // Finish the phrase search together. Changing pairs evicts the
  // worker's decoded windows and single-pair stem cache.
  if (trial.round < 4 && !djbeat::provenRemix(edge) && trial.best["outgoingStart"].toDouble() > 12.) {
    ++trial.round;
    m_finalists.prepend(std::move(trial));
    return nextAudition();
  }
  m_tried.insert(key);
  if (djbeat::provenRemix(edge)) {
    // Stop on the first playable arrangement. The next search starts from its destination.
    djbeat::Prepared plan;
    plan.from = djId(from);
    plan.to = djId(to);
    plan.quality = m_quality;
    plan.intensity = m_intensity;
    plan.round = trial.round;
    plan.outgoingDuration = outgoing;
    plan.incomingDuration = incoming;
    plan.header = result;
    plan.pcm = pcm;
    m_plans.insert(key, std::move(plan));
    return publishSearch();
  }
  nextAudition();
}

void BestMixController::fail(const QString &message) {
  if (auditioning()) {
    closeWorker();
    m_finalists.removeFirst();
    return nextAudition();
  }
  if (!m_partial.isEmpty()) {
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
