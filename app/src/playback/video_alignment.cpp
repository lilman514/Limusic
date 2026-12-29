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

#include "video_alignment.h"
#include "local/local_metadata.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFutureWatcher>
#include <QJsonObject>
#include <QProcess>
#include <QTimer>
#include <QtConcurrentRun>
#include <cmath>

namespace {
struct Scan {
  soundtrack::Print song, video;
};

// Both inputs are private loopback streams. Keep signed URLs out of process arguments.
Scan scan(const QUrl &album, const QUrl &video, int start) {
  QProcess a, b;
  QEventLoop loop;
  int pending = 2;
  auto launch = [&](QProcess &decoder, const QUrl &url) {
    decoder.setStandardErrorFile(QProcess::nullDevice());
    QObject::connect(&decoder, &QProcess::finished, &loop, [&] {
      if (!--pending) loop.quit();
    });
    QObject::connect(&decoder, &QProcess::errorOccurred, &loop, [&](QProcess::ProcessError error) {
      if (error == QProcess::FailedToStart) loop.quit();
    });
    decoder.start(local::ffmpegProgram(), {"-nostdin", "-v", "error", "-threads", "1",
        "-protocol_whitelist", "http,tcp", "-ss", QString::number(start), "-i", url.toString(),
        "-t", "300", "-vn", "-ac", "1", "-ar", "8000", "-f", "s16le", "pipe:1"});
  };
  QTimer::singleShot(1800, &loop, &QEventLoop::quit);
  launch(a, album);
  launch(b, video);
  loop.exec();
  for (auto *decoder : {&a, &b}) {
    if (decoder->state() != QProcess::NotRunning) {
      decoder->kill();
      decoder->waitForFinished(250);
    }
  }
  return {soundtrack::analyze(a.readAllStandardOutput()), soundtrack::analyze(b.readAllStandardOutput())};
}

bool canScan(const QJsonObject &stream) {
  return !stream.contains("provider") && stream.value("url").toString().startsWith("https://") &&
         stream.value("contentLength").toDouble() > 0 && stream.value("mimeType").toString().startsWith("audio/");
}
} // namespace

void VideoAlignment::prepare(const QJsonObject &album, const QJsonObject &video, double at,
                             std::function<void()> ready) {
  cancel();
  if ((!m_songPrint.empty() && !m_videoPrint.empty()) || !canScan(album) || !canScan(video)) {
    ready();
    return;
  }
  const QUrl songUrl = m_album.open(album), videoUrl = m_video.open(video);
  if (songUrl.isEmpty() || videoUrl.isEmpty()) {
    cancel();
    ready();
    return;
  }
  const int start = at < 240 ? 0 : int(at) - 150;
  auto *job = new QFutureWatcher<Scan>(this);
  m_job = job;
  QElapsedTimer elapsed;
  elapsed.start();
  connect(job, &QFutureWatcher<Scan>::finished, this, [this, job, start, elapsed, ready] {
    if (m_job != job)
      return;
    auto prints = job->result();
    cancel();
    m_start = start;
    m_songPrint = std::move(prints.song);
    m_videoPrint = std::move(prints.video);
    if (qEnvironmentVariableIsSet("ORCHARD_PLAYBACK_TIMING"))
      qInfo() << "Soundtrack scan (ms, frames)" << elapsed.elapsed() << m_songPrint.size() << m_videoPrint.size();
    ready();
  });
  job->setFuture(QtConcurrent::run(scan, songUrl, videoUrl, start));
}

double VideoAlignment::position(double at, bool toVideo) const {
  const auto &from = toVideo ? m_songPrint : m_videoPrint;
  const auto &to = toVideo ? m_videoPrint : m_songPrint;
  const auto match = soundtrack::locate(from, to, at - m_start);
  if (qEnvironmentVariableIsSet("ORCHARD_PLAYBACK_TIMING"))
    qInfo() << "Soundtrack match (from, to, score)" << at << match.position + m_start << match.confidence;
  return match.confidence > 0 ? m_start + match.position : at;
}

void VideoAlignment::cancel() {
  if (m_job) {
    m_job->deleteLater();
    m_job = nullptr;
  }
  m_album.clear();
  m_video.clear();
}

void VideoAlignment::reset() {
  cancel();
  m_songPrint.clear();
  m_videoPrint.clear();
}
