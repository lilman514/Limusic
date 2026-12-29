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

// Music video mode plays the video's own soundtrack, as mobile does, so intros
// and edits never drift the picture away from the sound.

#include "apple_music_stream.h"
#include "integrations/catalog_source.h"
#include "local/local_track.h"
#include "playback_controller.h"

QJsonObject PlaybackController::currentAudioStream() const { return m_proxy->stream(); }

bool PlaybackController::playVideoSource(const QJsonObject &stream, double at) {
  const QString id = m_track.value(QStringLiteral("id")).toString();
  cancelBlend();
  if (remoteActive() || m_crossfadeActive || id.isEmpty() || local::isLocalTrack(m_track) ||
      id == m_videoSourceTrackId)
    return false;
  // A track restored from the last session has no player until it first plays.
  ensurePlaybackBackend();
  m_prepared = true;
  if (at >= 0 && blendSource(stream, at, true))
    return true;
  m_videoSourceTrackId = id;
  prepareSourceSwitch(id, at < 0 ? position() : at);
  m_audioEngineOutput.fadeInSource();
  startResolvedStream(stream);
  return false;
}

void PlaybackController::resolveAppleVideo(const QString &appleVideoId,
                                           std::function<void(const QJsonObject &, const QString &)> done) {
  if (!m_appleStreams || !m_catalogSource || !m_catalogSource->apple()) {
    done({}, tr("Apple Music videos play while Apple is the music source."));
    return;
  }
  m_appleStreams->resolve(appleVideoId, std::move(done));
}

void PlaybackController::playAlbumSource(double at) {
  cancelBlend();
  const QString id = m_track.value(QStringLiteral("id")).toString();
  const bool active = !id.isEmpty() && id == m_videoSourceTrackId;
  if (!active || remoteActive())
    return;
  // The album cut can be shorter than the video; land just inside it.
  if (at < 0)
    at = position();
  const double albumLength = m_track.value(QStringLiteral("durationSeconds")).toDouble();
  if (albumLength > 1.0)
    at = qMin(at, albumLength - 1.0);
  if (blendSource(m_blend.album, at, false))
    return;
  m_videoSourceTrackId.clear();
  prepareSourceSwitch(id, at);
  // The full restart path, as a quality change uses: it clears the old media first,
  // so the resume seek waits for the new stream to load.
  startTrack(QVariantMap(m_track), false, at, m_resumePaused);
  m_audioEngineOutput.fadeInSource();
}

void PlaybackController::prepareSourceSwitch(const QString &trackId, double at) {
  ++m_generation;
  m_request = 0;
  // The video may resolve first, before the audio player has a source.
  if (!m_loading && m_error.isEmpty())
    m_resumePaused = !playing();
  m_error.clear();
  // Clearing the old media can emit LoadedMedia. Only the new source may consume the seek.
  if (m_player) {
    m_player->setSource(QUrl());
    m_audioEngineOutput.flush();
  }
  m_resumePosition = qMax(0.0, at);
  resetSkipTiming(trackId);
}

void PlaybackController::resetSkipTiming(const QString &trackId) {
  m_skipSegments.remove(trackId);
  for (auto it = m_skipRequests.begin(); it != m_skipRequests.end();)
    it = it.value() == trackId ? m_skipRequests.erase(it) : std::next(it);
}

// A spare decoder leaves the queued track and its Adaptive Mix preparation alone.
bool PlaybackController::blendSource(const QJsonObject &stream, double at, bool toVideo) {
  if (!playing() || m_loading || m_crossfadeActive || m_player->source().isEmpty() ||
      m_proxy->stream().isEmpty() || stream.isEmpty() || m_proxy->stream().contains("provider") ||
      stream.contains("provider") || duration() - position() < 2.0 || at < 0 ||
      stream.value("durationSeconds").toDouble() - at < 1.0)
    return false;
  if (!m_blend.player) {
    m_players[2] = std::make_unique<QMediaPlayer>();
    m_blend.player = m_players[2].get();
    m_blend.proxy = &m_proxies[2];
    m_audioEngineOutput.attachPlayer(m_blend.player);
    wirePlayer(m_blend.player);
    m_blend.timer.setSingleShot(true);
    connect(&m_blend.timer, &QTimer::timeout, this, &PlaybackController::failBlend);
    for (const auto &player : m_players) {
      auto *source = player.get();
      connect(source, &QMediaPlayer::mediaStatusChanged, this, [this, source](QMediaPlayer::MediaStatus status) {
        if (!m_blend.active || source != m_blend.player)
          return;
        if (status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia)
          startBlend();
        else if (status == QMediaPlayer::InvalidMedia || status == QMediaPlayer::EndOfMedia)
          m_blend.timer.start(0);
      });
      connect(source, &QMediaPlayer::seekableChanged, this, [this, source](bool seekable) {
        if (m_blend.active && source == m_blend.player && seekable)
          startBlend();
      });
    }
  }
  const auto url = m_blend.proxy->open(stream);
  if (url.isEmpty())
    return false;
  if (toVideo)
    m_blend.album = m_proxy->stream();
  m_blend.offset = at - position();
  m_blend.toVideo = toVideo;
  m_blend.active = true;
  m_blend.timer.start(3500);
  m_audioEngineOutput.setSurround(m_blend.player, false);
  m_blend.player->setSource(url);
  return true;
}

void PlaybackController::startBlend() {
  auto *incoming = m_blend.player;
  if (m_blend.mixing || !incoming->isSeekable() ||
      (incoming->mediaStatus() != QMediaPlayer::LoadedMedia &&
       incoming->mediaStatus() != QMediaPlayer::BufferedMedia))
    return;
  // Cue at the end of the queued samples, allowing a decoder block for startup.
  const double end = m_audioEngineOutput.outgoingEnd();
  const double clock = playing() && std::abs(end - position()) < 0.4 ? end : position();
  const double cue = qMax(0.0, clock + m_blend.offset + (playing() ? 0.020 : 0));
  m_blend.mixing = true;
  incoming->setPosition(qRound64(cue * 1000));
  if (!playing()) {
    incoming->pause();
    finishBlend();
    return;
  }
  if (!m_audioEngineOutput.beginCrossfade(incoming, m_track.value("id").toString(), 0.38, true)) {
    m_blend.timer.start(0);
    return;
  }
  m_blend.timer.start(2000);
  incoming->play();
}

void PlaybackController::cancelBlend() {
  if (!m_blend.active)
    return;
  if (m_blend.mixing && m_audioEngineOutput.crossfadeActive() && !m_audioEngineOutput.cancelCrossfade()) {
    finishBlend();
    return;
  }
  m_blend.timer.stop();
  m_blend.active = m_blend.mixing = false;
  m_blend.player->setSource({});
  m_blend.proxy->clear();
}

void PlaybackController::finishBlend() {
  if (!m_blend.active)
    return;
  if (m_audioEngineOutput.crossfadeActive())
    m_audioEngineOutput.cancelCrossfade();
  m_blend.timer.stop();
  m_blend.active = m_blend.mixing = false;
  const auto id = m_track.value("id").toString();
  const bool video = m_blend.toVideo;
  ++m_generation;
  std::swap(m_player, m_blend.player);
  std::swap(m_proxy, m_blend.proxy);
  m_videoSourceTrackId = video ? id : QString();
  resetSkipTiming(id);
  m_audioEngineOutput.setCurrentPlayer(m_player);
  m_audioEngineOutput.setPlaying(playing());
  m_blend.player->setSource({});
  m_blend.proxy->clear();
  m_lastPublishedPosition = position();
  m_retried = false;
  m_error.clear();
  const auto stream = m_proxy->stream();
  rememberStreamTracking(id, stream);
  m_track.insert("bitrate", stream.value("bitrate").toInt());
  applyStreamQuality();
  if (video)
    emit videoSourceReady();
  emit stateChanged();
  updateSystemMedia();
  savePlaybackState();
}

void PlaybackController::failBlend() {
  if (!m_blend.active)
    return;
  const double target = qMax(0.0, position() + m_blend.offset);
  const bool video = m_blend.toVideo;
  cancelBlend();
  if (video)
    emit videoSourceLost();
  else {
    m_blend.album = {};
    playAlbumSource(target);
  }
}
