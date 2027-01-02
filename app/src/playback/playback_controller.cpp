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
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR
 * A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
 * details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with Orchard. If not, see <https://www.gnu.org/licenses/>.
 */

#include "playback_controller.h"
#include "playback_helpers.h"
#include "gapless_playback.h"
#include "auth/auth_manager.h"
#include "home/home_controller.h"
#include "local/local_track.h"
#include "providers/qobuz/qobuz_service.h"
#include "providers/youtube/youtube_provider.h"
#include "system_media_bridge.h"
#include <QDebug>
#include <QJsonObject>
#include <QScopedValueRollback>
#include <QSettings>
#include <algorithm>

PlaybackController::PlaybackController(YouTubeProvider *provider,
                                       AuthManager *auth, HomeController *home,
                                       SystemMediaBridge *systemMedia,
                                       Integrations *integrations,
                                       AnimatedArtworkService *animatedArtwork,
                                       QobuzService *qobuz, QObject *parent)
    : QObject(parent), m_provider(provider), m_qobuz(qobuz), m_auth(auth), m_home(home),
      m_systemMedia(systemMedia), m_integrations(integrations),
      m_bestMix(provider, auth), m_slop(provider, auth),
      m_animatedArtworkService(animatedArtwork) {
  m_errorTimer.setSingleShot(true);
  m_errorTimer.setInterval(3200);
  connect(&m_errorTimer, &QTimer::timeout, this, [this] {
    m_error.clear();
    emit stateChanged();
  });
  connect(this, &PlaybackController::stateChanged, this,
          [this, shownError = QString()]() mutable {
    if (m_error == shownError)
      return;
    shownError = m_error;
    m_errorTimer.stop();
    if (!m_error.isEmpty())
      m_errorTimer.start();
  });
  m_adaptiveMix.setPlaybackPosition([this] { return !m_loading && playing() ? position() : -1.; });
  connect(&m_adaptiveMix, &AdaptiveMixController::modeChanged, this, [this] {
    if (!m_crossfadeActive && !m_switchingTrack) {
      clearPreparedTrack();
      prepareNextTrack();
    }
    emit stateChanged();
  });
  connect(&m_adaptiveMix, &AdaptiveMixController::replanRequested, this, [this] {
    if (m_crossfadeActive || !crossfadeEnabled() || !m_adaptiveMix.enabled())
      return;
    // A different render can use the same preloaded decoder and stream.
    m_adaptiveMix.clear();
    prepareNextTrack();
    maybeStartCrossfade();
  });
  connect(&m_adaptiveMix, &AdaptiveMixController::changed, this, &PlaybackController::stateChanged);
  connect(&m_adaptiveMix, &AdaptiveMixController::changed, this, &PlaybackController::verifyDjHead, Qt::QueuedConnection);
  connect(&m_bestMix, &BestMixController::changed, this, [this] {
    if (djSessionActive() && !m_dj.frozen && m_bestMix.auditioning() && !m_dj.mixAnchor.isEmpty()) {
      m_dj.status = tr("%1 up next · Comparing stem mixes").arg(m_queue.size());
      emit djSessionChanged();
    }
    if (djSessionActive() && !m_dj.frozen && !m_bestMix.busy() && !m_dj.mixAnchor.isEmpty())
      acceptDjOrder(m_bestMix.snapshot(), {}, {});
  }, Qt::QueuedConnection);
  m_gaplessEnabled =
      QSettings().value("playback/gaplessEnabled", false).toBool();
  m_exponentialVolumeEnabled =
      QSettings().value("playback/exponentialVolumeEnabled", false).toBool();
  m_crossfadeEnabled =
      QSettings().value("playback/crossfadeEnabled", true).toBool();
  QSettings mixSettings;
  // Move the DJ style out of the engine picker. Keep the other playback preferences intact.
  const bool djStyle = m_adaptiveMix.mixStyleChoice() == QStringLiteral("dj");
  const bool useDj = djStyle && m_crossfadeEnabled && m_adaptiveMix.requested();
  m_djMixes = mixSettings.value("playback/djMixes", useDj).toBool();
  if (djStyle && m_adaptiveMix.available()) {
    mixSettings.setValue("playback/djMixes", m_djMixes);
    m_adaptiveMix.setMixStyleChoice(QStringLiteral("balanced"));
  }
  m_adaptiveMix.setDjMode(djMixes());
  connect(this, &PlaybackController::stateChanged, this, [this] {
    if (!djSessionActive() && !m_crossfadeActive)
      m_adaptiveMix.setDjMode(djMixes());
  });
  m_crossfadeDuration =
      qBound(1, QSettings().value("playback/crossfadeDuration", 6).toInt(), 12);
  m_autoplayEnabled =
      QSettings().value("playback/autoplayEnabled", true).toBool();
  m_streamQuality = QSettings()
                        .value("playback/streamQuality", QStringLiteral("high"))
                        .toString();
  if (m_streamQuality != "saver" && m_streamQuality != "normal" &&
      m_streamQuality != "high" && m_streamQuality != "max" && m_streamQuality != "atmos") {
    m_streamQuality = QStringLiteral("high");
  }
  m_persistenceEnabled =
      QSettings().value("playback/persistenceEnabled", true).toBool();
  m_youtubeHistoryEnabled =
      QSettings().value("playback/youtubeHistoryEnabled", true).toBool();
  loadNonMusicSkipMode();
  m_queueLayout = QSettings().value(QStringLiteral("playback/queueLayout")).toString() == QLatin1String("continuous")
                      ? QStringLiteral("continuous") : QStringLiteral("upNext");
  m_repeatMode =
      QSettings()
          .value(QStringLiteral("playback/repeatMode"), QStringLiteral("off"))
          .toString();
  if (m_repeatMode != "off" && m_repeatMode != "all" && m_repeatMode != "one") {
    m_repeatMode = QStringLiteral("off");
  }
  m_shuffleEnabled =
      QSettings()
          .value(QStringLiteral("playback/shuffleEnabled"), false)
          .toBool();
  m_startupSave.setSingleShot(true);
  connect(&m_startupSave, &QTimer::timeout, this, &PlaybackController::schedulePlaybackSave);
  m_persistTimer.setInterval(10000);
  connect(&m_persistTimer, &QTimer::timeout, this,
          &PlaybackController::savePlaybackState);
  if (m_persistenceEnabled) {
    QSettings settings;
    const QVariantList savedQueue =
        settings.value(QStringLiteral("playback/persistedQueue")).toList();
    const QVariantList savedHistory =
        settings.value(QStringLiteral("playback/persistedHistory")).toList();
    const QVariantList savedShuffleSource =
        settings.value(QStringLiteral("playback/persistedShuffleSource"))
            .toList();
    if (!savedQueue.isEmpty())
      m_queue = sanitizeTrackList(savedQueue, 2500);
    if (!savedHistory.isEmpty())
      m_history = sanitizeTrackList(savedHistory, 50);
    if (!savedShuffleSource.isEmpty())
      m_orderedQueue = sanitizeTrackList(savedShuffleSource, 2500);
    else
      m_orderedQueue = m_queue;
  }
  connect(this, &PlaybackController::queueChanged, this,
          &PlaybackController::prepareNextTrack, Qt::QueuedConnection);
  connect(this, &PlaybackController::queueChanged, this, [this] {
    if (djSessionActive()) emit djSessionChanged();
    if (m_bestMixSorted &&
        (m_queue.isEmpty() || !retainedBestMixOrder(m_queue, m_bestMixSortedQueue)))
      clearBestMixOrder();
    if (!djSessionActive() && m_bestMix.busy() && !queueExtendsSnapshot(m_queue, m_bestMix.snapshot()))
      m_bestMix.cancel();
  });
  connect(&m_bestMix, &BestMixController::orderReady, this,
          [this](const QVariantList &snapshot, const QList<int> &order) {
            if (djSessionActive()) return acceptDjOrder(snapshot, order, m_bestMix.djPairs());
            if (djPlaylist() || m_crossfadeActive || !queueExtendsSnapshot(m_queue, snapshot)) return;
            const bool djOrder = m_bestMix.djOrdering();
            if (djOrder && (!djMixesAvailable() || m_bestMix.anchorId() != m_track.value("id").toString())) return;
            if (order.size() != snapshot.size()) return;
            QVariantList sorted;
            QSet<int> included;
            for (int index : order) {
              if (index < 0 || index >= snapshot.size() || included.contains(index)) return;
              sorted.append(snapshot.at(index));
              included.insert(index);
            }
            m_bestMixOriginal = m_queue;
            for (int index = snapshot.size(); index < m_queue.size(); ++index)
              sorted.append(m_queue.at(index));
            m_queue = sorted;
            m_orderedQueue = sorted;
            m_bestMixSortedQueue = sorted;
            m_bestMixSorted = true;
            if (djOrder) setDjMixes(true);
            refreshQueueHead(true);
            emit bestMixStateChanged();
            emit queueChanged();
            emit stateChanged();
            savePlaybackState();
          });
  connect(&m_audioEngineOutput, &AudioEngineOutput::crossfadeProgressChanged,
          this, [this](double progress) {
            if (!m_crossfadeActive)
              return;
            m_crossfadeProgress = std::clamp(progress, 0.0, 1.0);
            emit stateChanged();
          });
  connect(&m_audioEngineOutput, &AudioEngineOutput::crossfadeFinished, this,
          [this] { m_blend.mixing ? finishBlend() : finishCrossfade(); });
  connect(&m_audioEngineOutput, &AudioEngineOutput::decodedAudio, &m_slop,
          &SlopDetector::feed);
  connect(&m_slop, &SlopDetector::flagged, this, [this](const QString &trackId) {
    // An outgoing track flagged mid-crossfade is already on its way out.
    if (m_slop.skips() && !m_crossfadeActive &&
        m_track.value(QStringLiteral("id")).toString() == trackId)
      next();
  });
  connect(&m_slop, &SlopDetector::flagsChanged, this,
          &PlaybackController::purgeFlaggedFromQueue);
  connect(this, &PlaybackController::queueChanged, this,
          &PlaybackController::purgeFlaggedFromQueue);
  // Label lookups and whole-song scans run ahead of playback: current track first, then the queue.
  auto rescan = [this] {
    QVariantList tracks;
    // Local and Apple Music songs have no YouTube Music audio to look up or scan.
    if (!m_track.isEmpty() && !local::isLocalTrack(m_track) && !isAppleTrack(m_track))
      tracks.append(m_track);
    for (const QVariant &queued : m_queue.mid(0, 25)) {
      if (!local::isLocalTrack(queued.toMap()) && !isAppleTrack(queued.toMap()))
        tracks.append(queued);
    }
    m_slop.scan(tracks);
  };
  connect(this, &PlaybackController::queueChanged, this, rescan);
  connect(&m_slop, &SlopDetector::actionChanged, this, rescan);
  connect(&m_slop, &SlopDetector::audioScanChanged, this, rescan);
  connect(this, &PlaybackController::stateChanged, this, [this, rescan] {
    const QString id = m_track.value(QStringLiteral("id")).toString();
    if (id == m_scannedTrackId)
      return;
    m_scannedTrackId = id;
    resolveTrackAlbum();
    rescan();
  });
  connect(provider, &YouTubeProvider::resultReady, this,
          &PlaybackController::receiveStream);
  connect(provider, &YouTubeProvider::requestFailed, this,
          [this](quint64 id, const QString &message) {
            if (m_historyRequests.remove(id)) {
              qWarning() << "YouTube history request failed:" << message;
              return;
            }
            if (failedNonMusicSegments(id))
              return;
            if (id && (id == m_nextRequest || id == m_request) && YouTubeProvider::unavailableError(message)) {
              skipUnavailable(id == m_nextRequest);
              return;
            }
            if (id == m_nextRequest && m_nextRequest) {
              m_nextRequest = 0;
              failPreparedTrack(503);
              return;
            }
            if (id == m_albumRequest && m_albumRequest) {
              m_albumRequest = 0;
              return;
            }
            if (id == m_autoplayRequest && m_autoplayRequest) {
              m_autoplayRequest = 0;
              m_waitingForAutoplay = false;
              m_autoplayError = message;
              emit stateChanged();
            }
            if (id == m_request)
              fail(message);
            if (id == m_queueRequest) {
              m_queueRequest = 0;
              m_waitingForPage = false;
              m_queueError = message;
              emit queueChanged();
            }
          });
  if (home) {
    applyMasterVolume();
    connect(home, &HomeController::volumeChanged, this, [this] {
      applyMasterVolume();
      updateSystemMedia();
    });
  }
  auto maybePrepareAndRestore = [this] {
    if (!m_prepared && m_auth->isSignedIn()) {
      m_prepared = true;
      m_provider->invoke("playback.prepare", QJsonObject{});
      restorePlayback();
    }
  };
  if (home) {
    connect(home, &HomeController::stateChanged, this,
            [this, home, maybePrepareAndRestore] {
              if (!m_prepared && m_auth->isSignedIn() && !home->loading() &&
                  !home->sections().isEmpty()) {
                maybePrepareAndRestore();
              }
            });
  }
  connect(auth, &AuthManager::accountChanged, provider, &YouTubeProvider::resetAvailability);
  connect(auth, &AuthManager::accountChanged, this, [this] {
    if (!djSessionActive()) {
      const bool hadRating = !m_dj.transition.isEmpty();
      m_dj = {};
      if (hadRating) emit djSessionChanged();
      return;
    }
    stop();
    clearQueue();
    m_history.clear();
    emit historyChanged();
  });
  connect(auth, &AuthManager::sessionChanged, this,
          [this, maybePrepareAndRestore] {
            if (m_auth->isSignedIn()) {
              maybePrepareAndRestore();
            } else {
              m_provider->resetAvailability();
              clearQueue();
              m_history.clear();
              emit historyChanged();
              stop();
            }
          });
  if (m_auth->isSignedIn()) {
    maybePrepareAndRestore();
  }
  for (auto &streamProxy : m_proxies)
    wireStreamProxy(&streamProxy);
  attachQobuz();

  if (m_systemMedia) {
    connect(m_systemMedia, &SystemMediaBridge::attachedChanged, this,
            &PlaybackController::updateSystemMedia);
    connect(m_systemMedia, &SystemMediaBridge::commandReceived, this,
            [this](const QString &kind, const QVariant &value) {
              if (kind == QStringLiteral("play")) {
                play();
              } else if (kind == QStringLiteral("pause")) {
                pause();
              } else if (kind == QStringLiteral("play-pause")) {
                toggle();
              } else if (kind == QStringLiteral("stop")) {
                stop();
              } else if (kind == QStringLiteral("next")) {
                next();
              } else if (kind == QStringLiteral("previous")) {
                previous();
              } else if (kind == QStringLiteral("go-to")) {
                const int index = value.toInt();
                if (index >= 0) {
                  playQueueIndex(index);
                } else {
                  seek(0);
                  play();
                }
              } else if (kind == QStringLiteral("seek")) {
                seek(value.toDouble());
              } else if (kind == QStringLiteral("seek-relative")) {
                seek(shownPosition() + value.toDouble());
              } else if (kind == QStringLiteral("set-shuffle")) {
                setShuffleEnabled(value.toBool());
              } else if (kind == QStringLiteral("set-repeat-mode")) {
                // Same loop, different name tag: the native bridge calls "all"
                // "queue".
                const QString mode = value.toString();
                setRepeatMode(mode == QStringLiteral("queue")
                                  ? QStringLiteral("all")
                                  : mode);
              } else if (kind == QStringLiteral("set-volume")) {
                if (m_home) {
                  m_home->setVolume(value.toDouble());
                }
              }
            });
  }
}

void PlaybackController::applyMasterVolume() {
  const double volume = m_home ? m_home->volume() : 1.0;
  // UI and remote volume values stay in slider space; only output gain is curved.
  const double gain = m_exponentialVolumeEnabled ? volume * volume * volume : volume;
  m_audioEngineOutput.setMasterVolume(gain);
}

void PlaybackController::setExponentialVolumeEnabled(bool enabled) {
  if (m_exponentialVolumeEnabled == enabled)
    return;
  m_exponentialVolumeEnabled = enabled;
  QSettings().setValue("playback/exponentialVolumeEnabled", enabled);
  applyMasterVolume();
  emit stateChanged();
}

void PlaybackController::stop() {
  if (m_startupSave.isActive() && !m_switchingTrack) savePlaybackState();
  m_startupSave.stop();
  if (djSessionActive() && !m_switchingTrack) {
    QScopedValueRollback<bool> closing(m_switchingTrack, true);
    stopDjSession();
  }
  m_waitingForPage = false;
  cancelBlend();
  m_blend.album = {};
  reportYouTubeHistory(true);
  // Ignore timeline resets while both players are being cleared.
  clearPreparedTrack();
  if (!m_switchingTrack && m_dj.resetFeedback()) emit djSessionChanged();
  m_loading = true;
  cancelAutoplay();
  ++m_generation;
  m_request = 0;
  m_failedPreparedPair.clear();
  reportQobuzEnded(m_proxy, m_player);
  m_proxy->clear();
  if (m_player) {
    m_player->stop();
    m_player->setSource(QUrl());
  }
  m_audioEngineOutput.setPlaying(false);
  m_audioEngineOutput.flush();

  m_track.clear();
  m_audioEngineOutput.setActiveTrackId(QString());
  updateAnimatedArtwork();
  m_error.clear();
  m_loading = false;
  m_retried = false;
  m_resumePosition = 0.0;
  m_restoredDuration = 0.0;
  m_resumePaused = false;
  m_lastPublishedPosition = 0.0;
  m_persistTimer.stop();
  emit stateChanged();
  updateSystemMedia();
}
