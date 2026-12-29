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

#include "music_video_controller.h"

#include "apple_music_picture.h"
#ifdef Q_OS_MACOS
#include "apple_music_fairplay.h"
#endif
#include "apple_music_stream.h"
#include "integrations/apple_music.h"
#include "auth/auth_manager.h"
#include "letterbox.h"
#include "local/local_track.h"
#include "music_video_match.h"
#include "playback_controller.h"
#include "providers/youtube/youtube_provider.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QQuickItem>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSettings>
#include <QVideoFrame>
#include <QVideoSink>

namespace {

const QString kMaxHeightKey = QStringLiteral("musicVideo/maxHeight");
const QString kUpscalingKey = QStringLiteral("musicVideo/upscaling");
const QString kSharpnessKey = QStringLiteral("musicVideo/sharpness");

bool isYouTubeId(const QString &id) {
  static const QRegularExpression pattern(QStringLiteral("^[\\w-]{11}$"));
  return pattern.match(id).hasMatch();
}

bool isAppleSongId(const QString &id) { return id.startsWith(QStringLiteral("am.songs.")); }

} // namespace

MusicVideoController::MusicVideoController(YouTubeProvider *provider, AuthManager *auth,
                                           PlaybackController *playback, QObject *parent)
    : QObject(parent), m_provider(provider), m_auth(auth), m_playback(playback) {
  connect(m_playback, &PlaybackController::stateChanged, this, &MusicVideoController::syncTrack);
  connect(m_provider, &YouTubeProvider::resultReady, this, &MusicVideoController::receive);
  connect(m_provider, &YouTubeProvider::requestFailed, this, &MusicVideoController::fail);
  connect(m_playback, &PlaybackController::videoSourceReady, this, [this] {
    if (m_open && !m_source.isEmpty()) {
      setStatus(QStringLiteral("ready"));
      emit sourceChanged();
    }
  });
  connect(m_playback, &PlaybackController::videoSourceLost, this, [this] {
    setStatus(QStringLiteral("error"), tr("The video stream stopped, so the song is playing instead."));
  });
  connect(&m_proxy, &AudioStreamProxy::streamFailed, this, [this](int, const QString &message) {
    if (m_open && !m_source.isEmpty())
      setStatus(QStringLiteral("error"), message);
  });
  connect(&m_frameTimer, &QTimer::timeout, this, &MusicVideoController::sampleFrame);
  QSettings settings;
  m_maxHeight = settings.value(kMaxHeightKey, m_maxHeight).toInt();
  m_upscaling = settings.value(kUpscalingKey, m_upscaling).toBool();
  m_sharpness = qBound(0.0, settings.value(kSharpnessKey, m_sharpness).toDouble(), 1.0);
  loadPipSettings();
  syncTrack();
}

void MusicVideoController::setAppleMusic(AppleMusic *account) {
  if (m_applePicture || !AppleMusicStreams::available())
    return;
  m_account = account;
  m_applePicture = new AppleMusicPicture(account, m_playback, this);
  m_applePicture->setSink(m_sink);
  connect(m_applePicture, &AppleMusicPicture::started, this, [this] {
    m_height = m_applePicture->height();
    m_heights = m_applePicture->heights();
    setStatus(QStringLiteral("ready"));
  });
  connect(m_applePicture, &AppleMusicPicture::failed, this,
          [this](const QString &message) { setStatus(QStringLiteral("error"), message); });
#ifdef Q_OS_MACOS
  m_fairPlay = new AppleMusicFairPlay(account, m_playback, this);
  m_fairPlay->setSurface(qobject_cast<QQuickItem *>(m_nativeSurface));
  connect(m_fairPlay, &AppleMusicFairPlay::started, this, [this] { setStatus(QStringLiteral("ready")); });
  connect(m_fairPlay, &AppleMusicFairPlay::heightChanged, this, [this] {
    m_height = m_fairPlay->height();
    m_heights = m_fairPlay->heights();
    emit changed();
  });
  // Widevine still shows the 486p picture when FairPlay is refused.
  connect(m_fairPlay, &AppleMusicFairPlay::failed, this, [this] {
    m_fairPlayFailed = true;
    m_native = false;
    emit changed();
    if (m_open && m_apple)
      m_applePicture->start(m_videoId, m_maxHeight);
  });
#endif
  syncTrack();
}

void MusicVideoController::attachNative(QObject *item) {
  m_nativeSurface = item;
#ifdef Q_OS_MACOS
  if (m_fairPlay)
    m_fairPlay->setSurface(qobject_cast<QQuickItem *>(item));
#endif
}

void MusicVideoController::detachNative(QObject *item) {
  if (item == m_nativeSurface)
    attachNative(nullptr);
}

QRectF MusicVideoController::contentRect() const {
  return m_contentRect.isNull() ? QRectF(0, 0, 1, 1) : m_contentRect;
}

void MusicVideoController::watchFrames(QObject *sink) {
  m_sink = qobject_cast<QVideoSink *>(sink);
  m_sampledTime = -1;
  if (m_applePicture)
    m_applePicture->setSink(m_sink);
  if (m_sink && m_status == QStringLiteral("ready") && !letterbox::complete(m_contentRect))
    m_frameTimer.start(100);
  else
    m_frameTimer.stop();
}

// Polls the sink on the GUI thread; its frame signal can fire on the decoder thread.
void MusicVideoController::sampleFrame() {
  if (!m_sink) {
    m_frameTimer.stop();
    return;
  }
  const QVideoFrame frame = m_sink->videoFrame();
  if (!frame.isValid() || (frame.startTime() >= 0 && frame.startTime() == m_sampledTime))
    return;
  m_sampledTime = frame.startTime();
  // Grow only: a dark scene can hide picture, never invent it.
  const QRectF grown = letterbox::accumulate(m_contentRect, letterbox::contentRect(frame.toImage()));
  // Retry promptly after a black intro, then back off once the picture is known.
  const int interval = grown.isNull() ? 250 : 1000;
  if (m_frameTimer.interval() != interval)
    m_frameTimer.setInterval(interval);
  if (grown == m_contentRect)
    return;
  m_contentRect = grown;
  if (letterbox::complete(grown))
    m_frameTimer.stop();
  emit contentRectChanged();
}

void MusicVideoController::resetContentRect() {
  m_sampledTime = -1;
  m_frameTimer.stop();
  if (m_contentRect.isNull())
    return;
  m_contentRect = {};
  emit contentRectChanged();
}

void MusicVideoController::setMaxHeight(int height) {
  height = qMax(0, height);
  if (height == m_maxHeight)
    return;
  m_maxHeight = height;
  QSettings().setValue(kMaxHeightKey, height);
  emit changed();
  // The soundtrack keeps playing; only the picture is fetched again.
  if (m_open && !m_videoId.isEmpty())
    resolveStream();
}

void MusicVideoController::setUpscaling(bool enabled) {
  if (enabled == m_upscaling)
    return;
  m_upscaling = enabled;
  QSettings().setValue(kUpscalingKey, enabled);
  emit changed();
}

void MusicVideoController::setSharpness(double sharpness) {
  sharpness = qBound(0.0, sharpness, 1.0);
  if (qFuzzyCompare(sharpness, m_sharpness))
    return;
  m_sharpness = sharpness;
  QSettings().setValue(kSharpnessKey, sharpness);
  emit changed();
}

QString MusicVideoController::qualityNote() const {
#ifdef Q_OS_LINUX
  // Apple licenses taller renditions only to players with HDCP output, which Linux cannot report.
  if (m_apple)
    return tr("Apple limits videos on Linux to 486p.");
#endif
  return {};
}

bool MusicVideoController::available() const {
  return !m_videoId.isEmpty() && (m_status == QStringLiteral("available") ||
         m_status == QStringLiteral("loading") || m_status == QStringLiteral("ready"));
}

void MusicVideoController::show() {
  if (!available())
    return;
  if (m_open) {
    setMini(false);
    return;
  }
  const QString selectedId = m_trackId;
  // Watch is a play request. Expanding an existing mini player preserves pause.
  if (!m_playback->remoteActive() && !m_playback->playing())
    m_playback->play();
  if (selectedId != m_trackId || !available())
    return;
  m_open = true;
  m_retried = false;
  resolveStream();
}

void MusicVideoController::playVideo(const QVariantMap &media) {
  const QString id = media.value(QStringLiteral("id")).toString();
  if (id.isEmpty()) return;
  m_playback->playSong(media);
  if (m_trackId != id) return;
  // An explicit video row takes precedence over a pending song lookup for this id.
  if (m_provider->blockedVideos.contains(id)) return;
  if (isYouTubeId(id)) {
    m_searchRequest = 0;
    m_videoId = id;
  }
  if (m_videoId.isEmpty()) return;
  m_open = true;
  m_mini = false;
  m_retried = false;
  resolveStream();
}

void MusicVideoController::hide() {
  if (!m_open)
    return;
  returnToSong();
  setStatus(QStringLiteral("available"));
}

void MusicVideoController::returnToSong() {
  m_open = false;
  m_mini = false;
  m_streamRequest = 0;
  clearStream();
  QScopedValueRollback<bool> restoring(m_returning, true);
  m_playback->playAlbumSource(m_alignment.position(m_playback->position(), false));
}

void MusicVideoController::decoderFailed() {
  if (!m_open || m_source.isEmpty())
    return;
  if (m_retried) {
    setStatus(QStringLiteral("error"), tr("The video couldn't be played."));
    return;
  }
  m_retried = true;
  resolveStream();
}

// stateChanged also fires for position ticks, so only an id change does work.
void MusicVideoController::syncTrack() {
  const QVariantMap track = m_playback->shownTrack();
  const QString id = track.value(QStringLiteral("id")).toString();
  if (id == m_trackId || (m_returning && id.isEmpty()))
    return;
  m_alignment.reset();
  // Discovery belongs to the new song. Watching was a choice for the old one.
  m_open = false;
  m_mini = false;
  m_track = track;
  m_trackId = id;
  m_videoId.clear();
  m_fairPlayFailed = false;
  m_searchRequest = 0;
  m_streamRequest = 0;
  clearStream();
  m_appleSong = false;
  m_apple = m_applePicture && id.startsWith(QStringLiteral("am.music-videos."));
  if (m_apple) {
    m_videoId = track.value(QStringLiteral("appleId")).toString();
    if (m_videoId.isEmpty())
      m_videoId = id.section(QLatin1Char('.'), 2);
    setStatus(QStringLiteral("available"));
    return;
  }
  if (isAppleSongId(id) && !local::isLocalTrack(track)) {
    if (m_applePicture)
      appleLookup();
    else
      lookup();
    return;
  }
  if (id.isEmpty() || local::isLocalTrack(track) || !isYouTubeId(id)) {
    setStatus(QString());
    return;
  }
  lookup();
}

void MusicVideoController::lookup() {
  QString direct = musicvideo::directVideoId(m_track);
  if (direct.isEmpty() && m_lookups.contains(m_trackId))
    direct = m_lookups.value(m_trackId);
  if (!direct.isEmpty() || m_lookups.contains(m_trackId)) {
    m_videoId = m_provider->blockedVideos.contains(direct) ? QString() : direct;
    setStatus(m_videoId.isEmpty() ? QStringLiteral("unavailable") : QStringLiteral("available"));
    return;
  }
  setStatus(QStringLiteral("checking"));
  m_searchRequest = m_provider->invoke(QStringLiteral("catalog.search"), QJsonObject{
      {QStringLiteral("guest"), true},
      {QStringLiteral("query"), musicvideo::searchQuery(m_track)},
      {QStringLiteral("filter"), QStringLiteral("videos")}});
}

void MusicVideoController::appleLookup() {
  const auto found = m_appleLookups.constFind(m_trackId);
  if (found != m_appleLookups.cend()) {
    useAppleVideo(*found);
    return;
  }
  setStatus(QStringLiteral("checking"));
  const QString trackId = m_trackId;
  QString songId = m_track.value(QStringLiteral("appleId")).toString();
  if (songId.isEmpty())
    songId = trackId;
  m_account->musicVideo(songId, [this, trackId](const QJsonObject &page, const QString &error) {
    const QString videoId = page.value(QStringLiteral("videoId")).toString();
    // Failures stay uncached, so revisiting the song asks Apple again.
    if (error.isEmpty())
      m_appleLookups.insert(trackId, videoId);
    if (trackId == m_trackId)
      useAppleVideo(videoId);
  });
}

void MusicVideoController::useAppleVideo(const QString &videoId) {
  if (videoId.isEmpty()) {
    lookup();
    return;
  }
  m_apple = true;
  m_appleSong = true;
  m_videoId = videoId;
  setStatus(QStringLiteral("available"));
}

void MusicVideoController::resolveStream() {
  m_streamRequest = 0;
  clearStream();
  setStatus(QStringLiteral("loading"));
  if (m_apple) {
    m_native = m_fairPlay && !m_fairPlayFailed;
#ifdef Q_OS_MACOS
    if (m_native)
      m_fairPlay->start(m_videoId, m_maxHeight);
#endif
    if (!m_native)
      m_applePicture->start(m_videoId, m_maxHeight);
    // An Apple music video item already plays its own soundtrack; a song swaps to it.
    if (!m_appleSong)
      return;
    const QString trackId = m_trackId;
    const QString videoId = m_videoId;
    m_playback->resolveAppleVideo(videoId, [this, trackId, videoId](const QJsonObject &stream, const QString &error) {
      if (!m_open || trackId != m_trackId || videoId != m_videoId)
        return;
      if (stream.isEmpty()) {
        setStatus(QStringLiteral("error"), error);
        return;
      }
      m_playback->playVideoSource(stream);
    });
    return;
  }
  m_streamRequest = m_provider->invoke(QStringLiteral("playback.resolveVideo"), QJsonObject{
      {QStringLiteral("session"), m_auth->sessionObject()},
      {QStringLiteral("streamQuality"), QStringLiteral("high")},
      {QStringLiteral("maxHeight"), m_maxHeight},
      {QStringLiteral("track"), QJsonObject{{QStringLiteral("id"), m_videoId},
                                            {QStringLiteral("type"), QStringLiteral("video")}}}});
}

void MusicVideoController::receive(quint64 requestId, const QJsonValue &result) {
  if (requestId == 0)
    return;
  if (requestId == m_searchRequest) {
    m_searchRequest = 0;
    m_videoId = musicvideo::bestVideoId(m_track, musicvideo::videoCandidates(result.toObject()));
    m_lookups.insert(m_trackId, m_videoId);
    if (m_provider->blockedVideos.contains(m_videoId)) m_videoId.clear();
    setStatus(m_videoId.isEmpty() ? QStringLiteral("unavailable") : QStringLiteral("available"));
  } else if (requestId == m_streamRequest) {
    m_streamRequest = 0;
    if (!m_open)
      return;
    const QJsonObject stream = result.toObject();
    const QJsonObject audio = stream.value(QStringLiteral("audio")).toObject();
    auto start = [this, stream, audio] {
      m_source = m_proxy.open(stream);
      if (m_source.isEmpty()) {
        setStatus(QStringLiteral("error"), tr("The video stream could not be opened."));
        return;
      }
      m_height = stream.value(QStringLiteral("height")).toInt();
      m_heights = stream.value(QStringLiteral("heights")).toArray().toVariantList();
      const double at = m_alignment.position(m_playback->position(), true);
      if (m_playback->playVideoSource(audio.isEmpty() ? stream : audio, at))
        return;
      setStatus(QStringLiteral("ready"));
      emit sourceChanged();
    };
    if (m_videoId == m_trackId || m_playback->remoteActive() || m_playback->crossfadeActive())
      start();
    else
      m_alignment.prepare(m_playback->currentAudioStream(), audio, m_playback->position(), start);
  }
}

void MusicVideoController::fail(quint64 requestId, const QString &message) {
  if (requestId == 0)
    return;
  if (requestId == m_searchRequest) {
    m_searchRequest = 0;
    setStatus(QStringLiteral("unavailable"));
  } else if (requestId == m_streamRequest) {
    m_streamRequest = 0;
    if (YouTubeProvider::unavailableError(message)) {
      m_provider->blockedVideos.insert(m_videoId);
      returnToSong();
      m_videoId.clear();
      setStatus(QStringLiteral("unavailable"));
    } else {
      setStatus(QStringLiteral("error"), message);
    }
  }
}

void MusicVideoController::setStatus(const QString &status, const QString &error) {
  if (status == QStringLiteral("error")) {
    if (!m_open)
      return;
    returnToSong();
  }
  m_status = status;
  m_error = error;
  if (m_sink && status == QStringLiteral("ready") && !letterbox::complete(m_contentRect))
    m_frameTimer.start(100);
  else
    m_frameTimer.stop();
  emit changed();
}

void MusicVideoController::clearStream() {
  m_alignment.cancel();
  if (m_applePicture)
    m_applePicture->stop();
#ifdef Q_OS_MACOS
  if (m_fairPlay)
    m_fairPlay->stop();
#endif
  m_native = false;
  resetContentRect();
  m_height = 0;
  m_heights.clear();
  if (m_source.isEmpty())
    return;
  m_source.clear();
  m_proxy.clear();
  emit sourceChanged();
}
