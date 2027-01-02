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

#include "auth/auth_manager.h"
#include "local/local_track.h"
#include "playback_controller.h"
#include "dj_prepared.h"
#include "playback_helpers.h"
#include "providers/youtube/youtube_provider.h"
#include <QJsonObject>
#include <QScopedValueRollback>
#include <QSettings>
#include <algorithm>

void PlaybackController::setGaplessEnabled(bool enabled) {
  if (m_gaplessEnabled == enabled)
    return;
  m_gaplessEnabled = enabled;
  QSettings().setValue("playback/gaplessEnabled", enabled);
  if (enabled)
    prepareNextTrack();
  else if (!crossfadeEnabled())
    clearPreparedTrack();
  emit stateChanged();
}

bool PlaybackController::djMixesAvailable() const {
  return m_adaptiveMix.available() &&
         !remoteActive() && !isAppleTrack(m_track);
}

void PlaybackController::setDjMixes(bool enabled) {
  if (djSessionActive() || m_djMixes == enabled || (enabled && !djMixesAvailable())) return;
  m_djMixes = enabled;
  if (!enabled && m_dj.resetFeedback()) emit djSessionChanged();
  QSettings().setValue(QStringLiteral("playback/djMixes"), enabled);
  // The audible render owns its buffers until the handoff completes.
  if (!m_crossfadeActive) m_adaptiveMix.setDjMode(enabled);
  emit stateChanged();
}

void PlaybackController::setCrossfadeEnabled(bool enabled) {
  if (djSessionActive()) {
    if (enabled) return;
    stopDjSession();
  }
  if (!enabled && djMixes()) setDjMixes(false);
  if (m_crossfadeEnabled == enabled)
    return;
  if (!enabled && m_crossfadeActive)
    cancelCrossfadeTransition();
  if (!enabled)
    m_adaptiveMix.clear();
  m_crossfadeEnabled = enabled;
  QSettings().setValue(QStringLiteral("playback/crossfadeEnabled"), enabled);
  if (enabled)
    prepareNextTrack();
  else if (!m_gaplessEnabled)
    clearPreparedTrack();
  emit stateChanged();
}

void PlaybackController::setCrossfadeDuration(int seconds) {
  const int clamped = qBound(1, seconds, 12);
  if (m_crossfadeDuration == clamped)
    return;
  m_crossfadeDuration = clamped;
  QSettings().setValue(QStringLiteral("playback/crossfadeDuration"), clamped);
  emit stateChanged();
}

void PlaybackController::clearPreparedTrack() {
  if (m_crossfadeActive)
    cancelCrossfadeTransition();
  m_adaptiveMix.clear();
  m_nextRequest = 0;
  ++m_preparedResolveToken;
  m_preparedTrack.clear();
  m_preparedBitrate = 0;
  if (m_nextPlayer) {
    m_nextPlayer->stop();
    m_nextPlayer->setSource(QUrl());
  }
  m_nextProxy->clear();
}

// Queue edits must invalidate stale audio before the next decoder callback.
// Normal track advancement still needs its preload until startTrack takes it.
void PlaybackController::refreshQueueHead(bool replan) {
  if (m_crossfadeActive || m_repeatMode == "one")
    return;
  if (replan) m_failedPreparedPair.clear();
  if (!m_preparedTrack.isEmpty() &&
      (m_queue.isEmpty() || m_preparedTrack != m_queue.constFirst().toMap()))
    clearPreparedTrack();
  else if (replan && !m_adaptiveMix.pair().isEmpty())
    m_adaptiveMix.clear();
  prepareNextTrack();
  maybeStartCrossfade();
}

void PlaybackController::prepareNextTrack() {
  if ((!m_gaplessEnabled && !crossfadeEnabled()) || m_crossfadeActive ||
      m_switchingTrack || m_loading || m_track.isEmpty())
    return;
  if (!m_player || !m_nextPlayer)
    return;
  const double length = duration();
  const bool analyze = crossfadeEnabled() && m_adaptiveMix.enabled() && hasCrossfadeTarget();
  // Keep the first streaming buffers for the song the listener selected.
  if (analyze && djMixes() && !djSessionActive() && m_preparedTrack.isEmpty() &&
      length >= 30. && position() < .45 && m_startupTimer.isValid())
    return;
  const bool due = length > 0 && length - position() <= (analyze ? 600 : 30);
  if (m_preparedTrack.isEmpty() && !due)
    return;
  QVariantMap candidate;
  if (m_repeatMode == "one")
    candidate = m_track;
  else if (!m_queue.isEmpty())
    candidate = m_queue.first().toMap();
  else if (m_repeatMode == "all" && !m_shuffleEnabled)
    candidate =
        m_cyclePlayed.isEmpty() ? m_track : m_cyclePlayed.first().toMap();
  if (candidate.value("id") == m_preparedTrack.value("id"))
    return;
  if (!m_preparedTrack.isEmpty())
    clearPreparedTrack();
  if (candidate.isEmpty() || !due)
    return;
  // Only YouTube rows need an account; local files and downloads are always welcome.
  if (!m_auth->isSignedIn() && !local::isLocalTrack(candidate) && downloadedFileFor(candidate).isEmpty())
    return;
  if (offlineMode() && !local::isLocalTrack(candidate) && downloadedFileFor(candidate).isEmpty())
    return;
  const QString pair = m_track.value("id").toString() + "\n" +
                       candidate.value("id").toString();
  if (pair == m_failedPreparedPair)
    return;
  m_preparedTrack = candidate;
  m_preparedRetried = false;
  requestPreparedStream(false);
}

void PlaybackController::failPreparedTrack(int status) {
  const QVariantMap track = m_preparedTrack;
  clearPreparedTrack();
  if (track.isEmpty())
    return;
  if (qEnvironmentVariableIsSet("ORCHARD_PLAYBACK_TIMING"))
    qInfo() << "Playback: preload failed with HTTP" << status << "retried"
            << m_preparedRetried;
  // GVS serves the probe and first chunk before checking the PO token, so a
  // stale token only fails once the mix worker or player reads past 1 MiB.
  const bool retryable =
      status == 403 || status == 410 || status == 429 || status >= 500;
  if (retryable && !m_preparedRetried) {
    m_preparedTrack = track;
    m_preparedRetried = true;
    requestPreparedStream(true);
    return;
  }
  m_failedPreparedPair = djbeat::planKey(m_track["id"].toString(), track["id"].toString());
  if (m_dj.requireStems && !m_queue.isEmpty() && track["id"] == m_queue.first().toMap().value("id")) {
    m_dj.rejected.insert(m_failedPreparedPair);
    return reviseDjTail(0);
  }
  emit stateChanged();
}

bool PlaybackController::hasCrossfadeTarget() const {
  if (!crossfadeEnabled() || m_repeatMode == QStringLiteral("one") ||
      m_queue.isEmpty() || m_track.isEmpty())
    return false;
  const QVariantMap nextTrack = m_queue.first().toMap();
  return !nextTrack.value(QStringLiteral("id")).toString().isEmpty() &&
         nextTrack.value(QStringLiteral("id")) !=
             m_track.value(QStringLiteral("id"));
}

struct PlaybackController::MixTiming {
  enum Kind { None, Pending, Rendered, Fade } kind{None};
  double start{-1};
  double length{0};
};

// The UI and both playback paths share one deadline for the current pair.
PlaybackController::MixTiming PlaybackController::mixTiming() const {
  if (m_crossfadeActive) {
    const bool rendered = m_audioEngineOutput.adaptiveMixActive();
    return {rendered ? MixTiming::Rendered : MixTiming::Fade, m_crossfadeOutgoingDisplayDuration,
            m_crossfadeLength};
  }
  if (!hasCrossfadeTarget()) return {};
  const auto next = m_queue.constFirst().toMap();
  const auto pair = m_track.value("id").toString() + "\n" + next.value("id").toString();
  if (pair == m_failedPreparedPair) return {};
  const double actual = duration();
  if (actual <= m_crossfadeDuration) return {};
  const bool strict = djSessionActive() && !djSessionFrozen();
  if (strict && !m_adaptiveMix.enabled()) return {};
  if (!m_adaptiveMix.enabled())
    return {MixTiming::Fade, actual - m_crossfadeDuration, double(m_crossfadeDuration)};

  if (actual < 10 || spokenOrLive(m_track) || spokenOrLive(next) ||
      (!djSessionActive() && !m_shuffleEnabled && !m_bestMixSorted && isAlbumPlaythrough(m_track, next)))
    return {};

  const bool current = m_adaptiveMix.pair() == pair;
  if (strict) {
    if (!current || m_adaptiveMix.preparing()) return {MixTiming::Pending, actual - 6., 6.};
    const auto cue = m_adaptiveMix.outgoingStart();
    if (m_adaptiveMix.earlyBeatmatch() && position() <= cue + .25)
      return {MixTiming::Rendered, cue, m_adaptiveMix.duration()};
    return {};
  }
  if (current && m_adaptiveMix.pairChoice() == "full")
    return {};
  if (current && m_adaptiveMix.pairChoice() == "short") {
    const double seconds = std::min(2.0, double(m_crossfadeDuration));
    return {MixTiming::Fade, actual - seconds, seconds};
  }
  const double start = m_adaptiveMix.outgoingStart();
  if (current && m_adaptiveMix.ready() && start < actual && position() <= start + 0.25)
    return {MixTiming::Rendered, start, m_adaptiveMix.duration()};

  // A late or unsuitable render must not leave two ordinary songs with no transition.
  const double fade = std::min(3.0, double(m_crossfadeDuration));
  const double deadline = actual - fade;
  const bool waiting = actual >= 45 && (!current || m_adaptiveMix.preparing()) && position() < deadline;
  return {waiting ? MixTiming::Pending : MixTiming::Fade, deadline, fade};
}

QString PlaybackController::mixLabel() const {
  if (remoteActive()) return {};
  if (m_crossfadeActive) return tr("Mixing");
  const auto timing = mixTiming();
  if (timing.kind == MixTiming::None) return {};
  const int seconds = int(timing.start);
  const auto time = QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'));
  if (timing.kind == MixTiming::Pending) return tr("Mix ~%1").arg(time);
  return timing.kind == MixTiming::Rendered ? tr("Mix at %1").arg(time) : tr("Fade at %1").arg(time);
}

double PlaybackController::displayDuration() const {
  const double actual = duration();
  if (crossfadeActive()) {
    const double from = mixStart();
    const double incoming = transitionDuration() > 0.0 ? transitionDuration() : from;
    return std::max(1.0, from + (incoming - from) * crossfadeProgress());
  }
  const auto timing = mixTiming();
  return timing.start >= 0 ? std::max(1.0, timing.start) : actual;
}

double PlaybackController::displayPosition() const {
  if (crossfadeActive()) {
    const double from = mixStart();
    return std::max(0.0, from + (transitionPosition() - from) * crossfadeProgress());
  }
  return std::min(position(), std::max(0.0, displayDuration()));
}

bool PlaybackController::renderedMix() const { return mixTiming().kind == MixTiming::Rendered; }

double PlaybackController::mixStart() const { return mixTiming().start; }

double PlaybackController::mixDuration() const { return mixTiming().length; }

void PlaybackController::maybeStartCrossfade() {
  if (m_blend.active || !hasCrossfadeTarget() || m_crossfadeActive || m_loading || !playing() ||
      !m_player || !m_nextPlayer || m_preparedTrack.isEmpty() ||
      m_nextPlayer->source().isEmpty())
    return;
  const QVariantMap candidate = m_queue.first().toMap();
  if (candidate.value(QStringLiteral("id")) !=
      m_preparedTrack.value(QStringLiteral("id")))
    return;
  const auto preloadStatus = m_nextPlayer->mediaStatus();
  if (m_nextPlayer->error() != QMediaPlayer::NoError ||
      (preloadStatus != QMediaPlayer::LoadedMedia &&
       preloadStatus != QMediaPlayer::BufferingMedia &&
       preloadStatus != QMediaPlayer::BufferedMedia))
    return;
  const double actualDuration = duration();
  m_adaptiveMix.guardCue(position());
  auto timing = mixTiming();
  if (timing.kind == MixTiming::None) return;
  if (timing.kind == MixTiming::Pending) {
    const auto pair = djbeat::planKey(m_track.value("id").toString(), candidate.value("id").toString());
    if (pair == m_adaptiveMix.pair()) return;
    const bool strict = djSessionActive() && !djSessionFrozen() && m_dj.requireStems;
    auto plan = strict ? m_dj.prepared.value(pair) : djbeat::Prepared{};
    if (strict && plan.quality != youtubeQuality()) plan = {};
    auto next = candidate;
    if (m_nextPlayer->duration() > 0) next.insert("durationSeconds", m_nextPlayer->duration() / 1000.0);
    else if (strict && qAbs(next.value("durationSeconds").toDouble() - plan.incomingDuration) <= 1.)
      next.insert("durationSeconds", plan.incomingDuration);
    const bool avoid = (djSessionActive() || m_djMixes) && m_dj.avoidStemExchange(m_auth, pair);
    m_adaptiveMix.prepare(pair, m_player->source(), m_nextPlayer->source(), actualDuration, position(),
                          m_track, next, m_crossfadeDuration, false, avoid, strict ? &plan : nullptr);
    return;
  }
  const bool adaptive = timing.kind == MixTiming::Rendered;
  const double fadeStart = timing.start;
  if (adaptive) {
    // Begin once the queued audio has passed the render's opening frames, so
    // the join can be matched on audio both sides share.
    const double queued = m_audioEngineOutput.outgoingEnd();
    if ((queued >= 0.0 ? queued : position()) < fadeStart + 0.08)
      return;
  } else if (position() + 0.025 < fadeStart) {
    return;
  }
  const double fadeSeconds = std::min(timing.length, std::max(0.05, actualDuration - position()));

  m_adaptiveMix.lockPlan();
  m_crossfadeTrack = m_preparedTrack;
  m_crossfadeBitrate = m_preparedBitrate;
  m_crossfadeOutgoingDisplayDuration = adaptive ? fadeStart : std::max(fadeStart, position());
  m_crossfadeLength = adaptive ? timing.length : fadeSeconds;
  m_crossfadeIncomingDuration = m_nextPlayer->duration() / 1000.0;
  if (m_crossfadeIncomingDuration <= 0.0)
    m_crossfadeIncomingDuration =
        m_crossfadeTrack.value(QStringLiteral("durationSeconds")).toDouble();
  m_crossfadeProgress = 0.0;
  const auto trackId = m_crossfadeTrack.value(QStringLiteral("id")).toString();
  // The render owns any incoming tempo glide; the player only has to reach the
  // resume point as the overlap runs out. The DJ rides the fader, Qt just clocks in.
  const double cue =
      adaptive ? m_audioEngineOutput.beginAdaptiveMix(
                     m_nextPlayer, trackId, m_adaptiveMix.pcm(),
                     m_adaptiveMix.incomingCue(), fadeStart)
               : 0.0;
  const bool began =
      adaptive ? cue >= 0.0
               : m_audioEngineOutput.beginCrossfade(m_nextPlayer, trackId,
                                                    fadeSeconds);
  if (!began) {
    m_crossfadeTrack.clear();
    m_crossfadeBitrate = 0;
    m_crossfadeOutgoingDisplayDuration = 0.0;
    m_crossfadeIncomingDuration = 0.0;
    return;
  }
  m_crossfadeActive = true;
  qInfo().noquote() << "Playback: transition started"
                    << (adaptive ? (m_adaptiveMix.previewPair() ? "Limusic" : "Orchard") : "regular")
                    << (adaptive ? m_adaptiveMix.mixStyle() : QStringLiteral("fade"))
                    << "| live DJ" << djSessionActive() << "| seconds" << m_crossfadeLength
                    << "| bpm" << (adaptive ? m_adaptiveMix.mixBpm() : 0.)
                    << "| playlist DJ" << (djMixes() && !djSessionActive());
  if (djSessionActive() || djMixes()) {
    const auto label = adaptive ? m_adaptiveMix.mixStyle() : tr("Short fade");
    m_dj.pending = {{"from", sanitizeTrack(m_track)}, {"to", sanitizeTrack(m_crossfadeTrack)},
                    {"strategy", label.isEmpty() ? tr("Auto Mix") : label},
                    {"duration", m_crossfadeLength}, {"playlist", !djSessionActive()}};
    const auto diagram = adaptive ? m_adaptiveMix.mixDiagram() : QVariantMap{};
    m_dj.pending.insert("method", diagram.value("method", adaptive ? "adaptive" : "short_fade"));
    for (const auto *key : {"hybrid", "vocalShift", "remixOutgoing", "remixFrom", "remixTo", "tradePart",
                             "tradeFrom", "tradeTo", "interludeFrom", "interludeTo", "interludeBeats", "loopBeats"})
      if (diagram.contains(key)) m_dj.pending.insert(key, diagram.value(key));
    if (adaptive && m_adaptiveMix.measuredOverlap() >= 0.) {
      m_dj.pending.insert("overlapSeconds", m_adaptiveMix.measuredOverlap());
      m_dj.pending.insert("refinementPass", m_adaptiveMix.refinementPass());
      if (diagram.contains("longest")) m_dj.pending.insert("longestOverlap", diagram.value("longest"));
    }
    if (adaptive && djSessionActive()) {
      m_dj.pending.insert("djExit", m_adaptiveMix.djExit());
      m_dj.pending.insert("djEntry", m_adaptiveMix.djEntry());
    }
  }
  m_nextPlayer->setPosition(qRound64(cue * 1000));
  m_nextPlayer->play();
  emit stateChanged();
  updateIntegrations(); // The mix gets its own Discord cue, not 50 progress ticks.
}

void PlaybackController::cancelCrossfadeTransition() {
  if (!m_crossfadeActive) return;
  // The audio thread can finish the mix before the cancel reaches it. The new
  // song is already on the speakers, so the switch stands.
  if (!m_audioEngineOutput.cancelCrossfade()) {
    finishCrossfade();
    return;
  }
  m_dj.pending.clear();
  qInfo() << "Playback: transition canceled";
  if (m_nextPlayer) {
    m_nextPlayer->pause();
    m_nextPlayer->setPosition(0);
  }
  m_crossfadeActive = false;
  m_crossfadeProgress = 0.0;
  m_crossfadeOutgoingDisplayDuration = 0.0;
  m_crossfadeIncomingDuration = 0.0;
  m_crossfadeTrack.clear();
  m_crossfadeBitrate = 0;
  emit stateChanged();
  updateIntegrations();
}

void PlaybackController::finishCrossfade() {
  if (!m_crossfadeActive || m_crossfadeTrack.isEmpty() || !m_player ||
      !m_nextPlayer)
    return;
  const bool wasSwitchingTrack = m_switchingTrack;
  QScopedValueRollback<bool> switchingTrack(m_switchingTrack, true);
  QElapsedTimer switchTimer;
  switchTimer.start();
  const QVariantMap outgoingTrack = m_track;
  QMediaPlayer *outgoingPlayer = m_player;

  if (!m_suppressHistory && !outgoingTrack.isEmpty() &&
      outgoingTrack.value(QStringLiteral("id")) !=
          m_crossfadeTrack.value(QStringLiteral("id"))) {
    pushHistory(outgoingTrack);
  }
  if (!m_queue.isEmpty() &&
      m_queue.first().toMap().value(QStringLiteral("id")) ==
          m_crossfadeTrack.value(QStringLiteral("id"))) {
    m_cyclePlayed.append(outgoingTrack);
    const QVariantMap consumed = m_queue.takeFirst().toMap();
    m_orderedQueue.removeOne(consumed);
    emit queueChanged();
  }

  std::swap(m_player, m_nextPlayer);
  std::swap(m_proxy, m_nextProxy);
  reportQobuzEnded(m_nextProxy, outgoingPlayer);
  outgoingPlayer->stop();
  m_audioEngineOutput.setCurrentPlayer(m_player);
  m_audioEngineOutput.setPlaying(m_player->playbackState() ==
                                 QMediaPlayer::PlayingState);
  m_track = m_crossfadeTrack;
  qInfo() << "Playback: transition finished";
  const bool feedbackChanged = !m_dj.pending.isEmpty() || !m_dj.transition.isEmpty();
  m_dj.complete(m_auth);
  m_videoSourceTrackId.clear();
  m_blend.album = {};
  m_audioEngineOutput.setActiveTrackId(
      m_track.value(QStringLiteral("id")).toString());
  if (m_crossfadeBitrate > 0)
    m_track.insert(QStringLiteral("bitrate"), m_crossfadeBitrate);
  applyStreamQuality();
  reportQobuzStarted(m_proxy, m_player->position() / 1000.0);
  m_loading = false;
  m_error.clear();
  m_retried = false;
  m_resumePosition = 0.0;
  m_resumePaused = false;
  m_lastPublishedPosition = m_player->position() / 1000.0;
  m_crossfadeActive = false;
  m_crossfadeProgress = 0.0;
  m_crossfadeOutgoingDisplayDuration = 0.0;
  m_crossfadeIncomingDuration = 0.0;
  m_crossfadeTrack.clear();
  m_crossfadeBitrate = 0;
  m_nextRequest = 0;
  m_preparedTrack.clear();
  m_preparedBitrate = 0;
  if (m_nextPlayer) {
    m_nextPlayer->setSource(QUrl());
    m_nextPlayer->pause();
  }
  m_nextProxy->clear();
  m_adaptiveMix.clear();
  updateAnimatedArtwork();
  // The swap is complete; let Discord replace the mix cue with the new song now.
  m_switchingTrack = wasSwitchingTrack;
  emit stateChanged();
  updateSystemMedia();
  ensureAutoplay();
  if (djSessionActive() || feedbackChanged) emit djSessionChanged();
  prepareNextTrack();
  // The incoming decoder can finish while the audio thread completes the mix.
  if (m_player->mediaStatus() == QMediaPlayer::EndOfMedia)
    scheduleTrackEnd(m_player);
  savePlaybackState();
  if (qEnvironmentVariableIsSet("ORCHARD_PLAYBACK_TIMING"))
    qInfo() << "Playback: crossfade track switch took" << switchTimer.elapsed() << "ms";
}
