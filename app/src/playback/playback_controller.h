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

#pragma once

#include "audio_engine_output.h"
#include "adaptive_mix/adaptive_mix_controller.h"
#include "best_mix_controller.h"
#include "dj_session.h"
#include "slop_detector.h"
#include "audio_stream_proxy.h"
#include "playback_remote.h"
#include "local/local_track.h"
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QMediaPlayer>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariant>
#include <algorithm>
#include <memory>

class YouTubeProvider;
class AuthManager;
class HomeController;
class SystemMediaBridge;
class Integrations;
class AnimatedArtworkService;
class ConnectivityMonitor;
class DownloadManager;
class QobuzService;
class AppleMusic;
class AppleMusicStreams;
class CatalogSource;

class PlaybackController final : public QObject {
  Q_OBJECT
  Q_PROPERTY(QVariantMap track READ shownTrack NOTIFY stateChanged)
  Q_PROPERTY(QString queueError READ queueError NOTIFY queueChanged)
  Q_PROPERTY(QVariantList queue READ shownQueue NOTIFY queueChanged)
  Q_PROPERTY(QVariantList history READ shownHistory NOTIFY historyChanged)
  Q_PROPERTY(QString queueLayout READ queueLayout WRITE setQueueLayout NOTIFY queueLayoutChanged)
  Q_PROPERTY(BestMixController *bestMix READ bestMix CONSTANT)
  Q_PROPERTY(bool djPlaylist READ djPlaylist NOTIFY stateChanged)
  Q_PROPERTY(QString djSearchStatus READ djSearchStatus NOTIFY djSessionChanged)
  Q_PROPERTY(bool djMixes READ djMixes WRITE setDjMixes NOTIFY stateChanged)
  Q_PROPERTY(bool djMixesAvailable READ djMixesAvailable NOTIFY stateChanged)
  Q_PROPERTY(bool djSessionActive READ djSessionActive NOTIFY djSessionChanged)
  Q_PROPERTY(bool djSessionFrozen READ djSessionFrozen NOTIFY djSessionChanged)
  Q_PROPERTY(QVariantList djSessionTracks READ djSessionTracks NOTIFY djSessionChanged)
  Q_PROPERTY(QVariantMap djSessionTransition READ djSessionTransition NOTIFY djSessionChanged)
  Q_PROPERTY(bool bestMixSorted READ bestMixSorted NOTIFY bestMixStateChanged)
  Q_PROPERTY(bool gaplessEnabled READ gaplessEnabled WRITE setGaplessEnabled NOTIFY stateChanged)
  Q_PROPERTY(bool exponentialVolumeEnabled READ exponentialVolumeEnabled WRITE setExponentialVolumeEnabled NOTIFY stateChanged)
  Q_PROPERTY(bool crossfadeEnabled READ crossfadeEnabled WRITE setCrossfadeEnabled NOTIFY stateChanged)
  Q_PROPERTY(int crossfadeDuration READ crossfadeDuration WRITE setCrossfadeDuration NOTIFY stateChanged)
  Q_PROPERTY(AdaptiveMixController *adaptiveMix READ adaptiveMix CONSTANT)
  Q_PROPERTY(QVariantMap transitionTrack READ transitionTrack NOTIFY stateChanged)
  Q_PROPERTY(double transitionPosition READ transitionPosition NOTIFY stateChanged)
  Q_PROPERTY(double transitionDuration READ transitionDuration NOTIFY stateChanged)
  Q_PROPERTY(bool renderedMix READ renderedMix NOTIFY stateChanged)
  Q_PROPERTY(bool crossfadeActive READ crossfadeActive NOTIFY stateChanged)
  Q_PROPERTY(double crossfadeProgress READ crossfadeProgress NOTIFY stateChanged)
  Q_PROPERTY(double displayPosition READ shownDisplayPosition NOTIFY stateChanged)
  Q_PROPERTY(double displayDuration READ shownDisplayDuration NOTIFY stateChanged)
  Q_PROPERTY(QString mixLabel READ mixLabel NOTIFY stateChanged)
  Q_PROPERTY(double mixStart READ mixStart NOTIFY stateChanged)
  Q_PROPERTY(double mixDuration READ mixDuration NOTIFY stateChanged)
  Q_PROPERTY(bool autoplayEnabled READ autoplayEnabled WRITE setAutoplayEnabled NOTIFY stateChanged)
  Q_PROPERTY(bool playbackPersistenceEnabled READ playbackPersistenceEnabled WRITE setPlaybackPersistenceEnabled NOTIFY stateChanged)
  Q_PROPERTY(bool youtubeHistoryEnabled READ youtubeHistoryEnabled WRITE setYouTubeHistoryEnabled NOTIFY stateChanged)
  // "off", "button" (offer Skip) or "auto" for SponsorBlock non-music spans.
  Q_PROPERTY(QString nonMusicSkipMode READ nonMusicSkipMode WRITE setNonMusicSkipMode NOTIFY stateChanged)
  // The non-music span under the playhead, or empty. Drives the Skip button.
  Q_PROPERTY(QVariantMap nonMusicSegment READ nonMusicSegment NOTIFY stateChanged)
  Q_PROPERTY(QVariantList skipSegments READ skipSegments NOTIFY stateChanged)
  Q_PROPERTY(bool autoplayLoading READ autoplayLoading NOTIFY stateChanged)
  Q_PROPERTY(QString autoplayError READ autoplayError NOTIFY stateChanged)
  Q_PROPERTY(QString streamQuality READ streamQuality WRITE setStreamQuality NOTIFY streamQualityChanged)
  Q_PROPERTY(QString audioQuality READ streamQuality WRITE setStreamQuality NOTIFY streamQualityChanged)
  // Signed in to Qobuz here, or on a connected Connect peer whose session this desktop borrows.
  Q_PROPERTY(bool qobuzReachable READ qobuzReachable NOTIFY streamQualityChanged)
  Q_PROPERTY(bool shuffleEnabled READ shownShuffle WRITE setShuffleEnabled NOTIFY stateChanged)
  Q_PROPERTY(QString repeatMode READ shownRepeatMode WRITE setRepeatMode NOTIFY stateChanged)
  Q_PROPERTY(bool playing READ shownPlaying NOTIFY stateChanged)
  Q_PROPERTY(bool loading READ shownLoading NOTIFY stateChanged)
  Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
  Q_PROPERTY(double position READ shownPosition NOTIFY stateChanged)
  Q_PROPERTY(double audiblePosition READ shownAudiblePosition NOTIFY stateChanged)
  Q_PROPERTY(double duration READ shownDuration NOTIFY stateChanged)
  Q_PROPERTY(int bitrate READ bitrate NOTIFY stateChanged)
  Q_PROPERTY(bool canGoNext READ shownCanGoNext NOTIFY stateChanged)
  Q_PROPERTY(bool canGoPrevious READ shownCanGoPrevious NOTIFY stateChanged)
  Q_PROPERTY(bool remoteActive READ remoteActive NOTIFY stateChanged)
  Q_PROPERTY(QString animatedArtworkUrl READ animatedArtworkUrl NOTIFY animatedArtworkUrlChanged)
  Q_PROPERTY(AudioEngineOutput *audioEngine READ audioEngine CONSTANT)
  Q_PROPERTY(SlopDetector *slop READ slop CONSTANT)
public:
  PlaybackController(YouTubeProvider *provider, AuthManager *auth,
                     HomeController *home,
                     SystemMediaBridge *systemMedia = nullptr,
                     Integrations *integrations = nullptr,
                     AnimatedArtworkService *animatedArtwork = nullptr,
                     QobuzService *qobuz = nullptr,
                     QObject *parent = nullptr);
  ~PlaybackController() override;
  QVariantMap track() const { return m_track; }
  QString animatedArtworkUrl() const { return m_animatedArtworkUrl; }
  AudioEngineOutput *audioEngine() { return &m_audioEngineOutput; }
  SlopDetector *slop() { return &m_slop; }
  int bitrate() const;
  QString queueError() const { return m_queueError; }
  QVariantList queue() const { return m_queue; }
  BestMixController *bestMix() { return &m_bestMix; }
  bool djPlaylist() const;
  bool djMixesAvailable() const;
  bool djMixes() const { return m_djMixes && djMixesAvailable(); }
  void setDjMixes(bool enabled);
  QString djSearchStatus() const { return m_dj.status; }
  bool djSessionActive() const { return m_dj.active; }
  bool djSessionFrozen() const { return m_dj.frozen; }
  QVariantList djPreviewOrder(const QVariantList &tracks) const;
  QVariantList djSessionTracks() const;
  QString downloadedFileFor(const QVariantMap &track) const;
  QVariantMap djSessionTransition() const { return m_dj.transition; }
  Q_INVOKABLE bool startDjSession(const QVariantList &tracks, bool discover, bool frozen = false);
  bool startPreparedDjSession(const QVariantList &tracks, bool discover, bool frozen, int verified,
                              const QSet<QString> &previewed = {}, const djbeat::Selection &selection = {});
  Q_INVOKABLE void stopDjSession();
  Q_INVOKABLE void acceptDjCandidates(int requestId, const QVariantList &tracks);
  Q_INVOKABLE void rateDjTransition(int vote);
  Q_INVOKABLE void rateDjFactor(const QString &transitionId, const QString &factor, int score);
  bool bestMixSorted() const { return m_bestMixSorted; }
  bool playing() const;
  bool loading() const { return m_loading; }
  QString errorMessage() const { return m_error; }
  double position() const;
  double audiblePosition() const;
  double duration() const;
  bool gaplessEnabled() const { return m_gaplessEnabled; }
  void setGaplessEnabled(bool enabled);
  bool exponentialVolumeEnabled() const { return m_exponentialVolumeEnabled; }
  void setExponentialVolumeEnabled(bool enabled);
  bool crossfadeEnabled() const { return m_crossfadeEnabled || djSessionActive() || djMixes(); }
  void setCrossfadeEnabled(bool enabled);
  int crossfadeDuration() const { return m_crossfadeDuration; }
  void setCrossfadeDuration(int seconds);
  AdaptiveMixController *adaptiveMix() { return &m_adaptiveMix; }
  QVariantMap transitionTrack() const;
  double transitionPosition() const;
  double transitionDuration() const;
  bool crossfadeActive() const;
  double crossfadeProgress() const;
  double displayPosition() const;
  double displayDuration() const;
  QString mixLabel() const;
  bool renderedMix() const;
  double mixStart() const;
  double mixDuration() const;
  bool autoplayEnabled() const { return m_autoplayEnabled; }
  bool autoplayLoading() const { return m_autoplayRequest != 0; }
  QString autoplayError() const { return m_autoplayError; }
  void setAutoplayEnabled(bool enabled);
  Q_INVOKABLE void retryAutoplay();
  bool playbackPersistenceEnabled() const { return m_persistenceEnabled; }
  void setPlaybackPersistenceEnabled(bool enabled);
  bool youtubeHistoryEnabled() const { return m_youtubeHistoryEnabled; }
  void setYouTubeHistoryEnabled(bool enabled);
  QString nonMusicSkipMode() const;
  void setNonMusicSkipMode(const QString &mode);
  QVariantMap nonMusicSegment() const;
  QVariantList skipSegments() const;
  Q_INVOKABLE void skipNonMusic();
  Q_INVOKABLE void restorePlayback();
  Q_INVOKABLE void savePlaybackState();
  Q_INVOKABLE void savePage(const QVariantMap &page);
  Q_INVOKABLE QVariantMap restoredPage() const;
  QString streamQuality() const;
  QString youtubeQuality() const;
  void setStreamQuality(const QString &quality);
  bool shuffleEnabled() const { return m_shuffleEnabled; }
  QString repeatMode() const { return m_repeatMode; }
  QVariantList history() const { return m_history; }
  QString playbackVideoId(const QString &trackId) const {
    return m_playbackVideoIds.value(trackId);
  }
  // Drop transient stream keys so saved tracks never carry an expired URL.
  static QVariantMap sanitizeTrack(const QVariantMap &track);
  static QVariantList sanitizeTrackList(const QVariantList &tracks, int maxItems = 2500);
  bool canGoNext() const;
  void setShuffleEnabled(bool enabled);
  void setRepeatMode(const QString &mode);
  Q_INVOKABLE void cycleRepeatMode();
  bool canGoPrevious() const;

  Q_INVOKABLE void playSong(const QVariantMap &track);
  Q_INVOKABLE void startMix(const QVariantMap &track);
  Q_INVOKABLE void playCollection(const QVariantList &tracks,
                                  int startIndex = 0, bool shuffle = false,
                                  const QString &playlistId = {},
                                  const QString &continuation = {});
  Q_INVOKABLE void retryQueueLoading();
  Q_INVOKABLE void enqueue(const QVariantMap &track, bool playNext = false);
  Q_INVOKABLE void removeFromQueue(int index);
  Q_INVOKABLE void clearQueue();
  Q_INVOKABLE void toggleBestMix();
  Q_INVOKABLE void moveQueueItem(int from, int to);
  Q_INVOKABLE void playQueueIndex(int index);
  // Rewinds to an already played song; the songs in between return to the front of the queue.
  Q_INVOKABLE void playHistoryIndex(int index);
  Q_INVOKABLE void play();
  Q_INVOKABLE void pause();
  Q_INVOKABLE void toggle();
  Q_INVOKABLE void seek(double seconds);
  Q_INVOKABLE void seekBy(double seconds);
  Q_INVOKABLE void stop();
  Q_INVOKABLE void next();
  // restart=false skips back even when the song is past its opening seconds.
  Q_INVOKABLE void previous(bool restart = true);

  QJsonObject currentAudioStream() const;
  bool playVideoSource(const QJsonObject &stream, double at = -1);
  void playAlbumSource(double at = -1);
  // Resolves an Apple music video's soundtrack for playVideoSource; fails when Apple playback is unavailable.
  void resolveAppleVideo(const QString &appleVideoId,
                         std::function<void(const QJsonObject &stream, const QString &error)> done);

  // Plain getters describe this desktop. The shown getters follow a Connect target.
  void setRemote(PlaybackRemote *remote);
  // Set before the first stream; the range reader keeps this pointer.
  void setRemoteProvider(RemoteProvider *provider);
  void setOfflineSources(DownloadManager *downloads, ConnectivityMonitor *connectivity);
  void setAppleMusic(AppleMusic *account, CatalogSource *source);
  bool offlineMode() const;
  // Connect roles moved, so a peer's provider session may have come or gone.
  void remoteProviderChanged();
  bool qobuzReachable() const;
  bool remoteActive() const { return m_remote && m_remote->active(); }
  // The remote's state moved or remote mode toggled.
  void remoteChanged();
  QVariantMap shownTrack() const;
  QVariantList shownQueue() const;
  QVariantList shownHistory() const;
  QString queueLayout() const { return m_queueLayout; }
  void setQueueLayout(const QString &layout);
  bool shownPlaying() const;
  bool shownLoading() const;
  double shownPosition() const;
  double shownAudiblePosition() const;
  double shownDuration() const;
  double shownDisplayPosition() const;
  double shownDisplayDuration() const;
  bool shownShuffle() const;
  QString shownRepeatMode() const;
  bool shownCanGoNext() const;
  bool shownCanGoPrevious() const;
  // Starts `tracks[index]` at `position` with the rest queued, as a Connect transfer needs.
  void playFrom(const QVariantList &tracks, int index, double position, bool play);
signals:
  void queueChanged();
  void historyChanged();
  void queueLayoutChanged();
  void bestMixStateChanged();
  void djSessionChanged();
  void needDjCandidates(const QVariantMap &seed, bool discover, int requestId);
  void stateChanged();
  // The music video stream feeding the audio engine failed; album audio takes over.
  void videoSourceLost();
  void videoSourceReady();
  void streamQualityChanged();
  void animatedArtworkUrlChanged();
private:
  friend class PlaybackRecoveryTest;
  bool forwardRemote(const QString &action, const QVariantMap &args = {});
  PlaybackRemote *m_remote{nullptr};
  void updateAnimatedArtwork();
  void ensureAutoplay();
  DjSession m_dj;
  int m_djSerial{0};
  void refillDjQueue();
  void djQueueExtended(bool first);
  void requestMoreDjSongs(const QVariantMap &anchor);
  bool resumeDjRun();
  void addDjCandidates(const QVariantList &tracks);
  void startDjBestMix(const QVariantMap &anchor, const QVariantList &batch);
  void acceptDjOrder(const QVariantList &batch, const QList<int> &order, const QJsonArray &pairs);
  void scheduleDjSearch(int delay);
  void verifyDjHead();
  void reviseDjTail(int keep, const QVariantMap &priority = {});
  void purgeFlaggedFromQueue();
  void cancelAutoplay();
  void resolveTrackAlbum();
  bool m_autoplayEnabled{true}, m_mixRequest{false};
  QString m_streamQuality{QStringLiteral("high")};
  bool m_qobuzWasReachable{false};
  double m_resumePosition{0.0}, m_restoredDuration{0.0};
  bool m_resumePaused{false};
  bool m_waitingForPage{false}, m_waitingForAutoplay{false};
  quint64 m_autoplayRequest{0}, m_albumRequest{0};
  QString m_autoplaySeed, m_autoplaySuppressed, m_autoplayError;
  void applyAutoplay(const QJsonArray &result);
  void appendPlaylistTracks(const QString &playlistId, const QVariantList &tracks);
  void clearBestMixOrder();
  void cancelQueueLoading();
  void startTrack(const QVariantMap &track, bool replaceQueue = false,
                  double initialPosition = 0.0, bool startPaused = false);
  void updateSystemMedia();
  void applyMasterVolume();
  void updateIntegrations();
  void receiveStream(quint64 id, const QJsonValue &result);
  void ensurePlaybackBackend();
  void wirePlayer(QMediaPlayer *source);
  void scheduleTrackEnd(QMediaPlayer *source);
  void wireStreamProxy(AudioStreamProxy *proxy);
  void scheduleStreamRecovery(bool retryable, const QString &message);
  void applyPendingResume();
  void skipUnavailable(bool preload);
  void fail(const QString &message);
  void trackYouTubeHistory(double position);
  void reportYouTubeHistory(bool final);
  void rememberStreamTracking(const QString &trackId, const QJsonObject &stream);
  void startLocalFile();
  void openPreparedLocal();
  void noteLocalMetadata(QMediaPlayer *source);
  void openFile(const QString &path, int bitrate);
  void openPreparedFile(const QString &path, int bitrate);
  void startResolvedStream(const QJsonObject &stream);
  void openPreparedStream(const QJsonObject &stream);
  void attachQobuz();
  void installRangeReaders();
  bool qobuzEligible(const QVariantMap &track) const;
  bool localQobuzActive() const;
  // Local Qobuz, or a Connect peer's when only it is signed in.
  bool qobuzAvailable() const;
  void resolveQobuz(const QVariantMap &track, std::function<void(const QJsonValue &, const QString &)> done);
  RemoteProvider *m_remoteProvider{nullptr};
  void startAppleTrack();
  // The rest of an Apple Music library playlist queued before it finished loading.
  void loadAppleQueuePage();
  // The song's stream through the proxies, on the current or spare player.
  void resolveAppleStream(const QVariantMap &track, bool prepared);
  // Catalog id while the song plays from Apple Music as the music source, else empty.
  QString appleMixId(const QVariantMap &track) const;
  // Apple's audio analysis of both songs for adaptive mix; false while it is still being fetched.
  bool appleMixAnalyses(const QVariantMap &current, const QVariantMap &next, QJsonObject &outgoing,
                        QJsonObject &incoming);
  // Next songs from Apple's station for [seed] (am.songs or am.stations id); false when unavailable.
  bool requestAppleAutoplay(const QString &seed, bool mix);
  // am.stations id while the queue plays a station; it refills even with Autoplay off.
  QString m_appleStation;
  QHash<QString, QJsonObject> m_appleAnalyses;
  bool m_appleAnalysisPending{false};
  // Exists where orchard-widevine-host can run.
  AppleMusicStreams *m_appleStreams{nullptr};
  AppleMusic *m_appleAccount{nullptr};
  CatalogSource *m_catalogSource{nullptr};
  void startDownloadedFile(const QString &path);
  void applyOffline();
  DownloadManager *m_downloads{nullptr};
  ConnectivityMonitor *m_connectivity{nullptr};
  void requestStream(bool refreshStream = false, bool tryQobuz = true);
  void requestPreparedStream(bool refreshStream);
  QJsonObject qobuzStream(const QVariantMap &track, const QJsonValue &result) const;
  void applyStreamQuality();
  void reportQobuzStarted(AudioStreamProxy *proxy, double position);
  void reportQobuzEnded(AudioStreamProxy *proxy, QMediaPlayer *player);

  YouTubeProvider *m_provider;
  QobuzService *m_qobuz{nullptr};
  // Invalidates a preload's pending Qobuz or Apple Music lookup; YouTube preloads use m_nextRequest.
  quint64 m_preparedResolveToken{0};
  bool m_qobuzWasActive{false};
  bool m_qobuzWasConnected{false};
  AuthManager *m_auth;
  HomeController *m_home;
  SystemMediaBridge *m_systemMedia;
  Integrations *m_integrations;
  bool m_switchingTrack = false;
  struct MixTiming;
  MixTiming mixTiming() const;
  void refreshQueueHead(bool replan = false);
  void prepareNextTrack();
  void clearPreparedTrack();
  void failPreparedTrack(int status);
  void maybeStartCrossfade();
  void finishCrossfade();
  void cancelCrossfadeTransition();
  bool hasCrossfadeTarget() const;
  std::unique_ptr<QMediaPlayer> m_players[3];
  QMediaPlayer *m_player{nullptr}, *m_nextPlayer{nullptr};
  struct PlayerTimeline {
    double position{0.0};
    bool paused{false};
  };
  QHash<QMediaPlayer *, PlayerTimeline> m_playerTimelines;
  AudioEngineOutput m_audioEngineOutput;
  AdaptiveMixController m_adaptiveMix;
  BestMixController m_bestMix;
  SlopDetector m_slop;
  QString m_scannedTrackId;
  AudioStreamProxy m_proxies[3];
  AudioStreamProxy *m_proxy{&m_proxies[0]}, *m_nextProxy{&m_proxies[1]};
  bool m_gaplessEnabled{false}, m_exponentialVolumeEnabled{false};
  bool m_crossfadeEnabled{true}, m_djMixes{false};
  int m_crossfadeDuration{6};
  bool m_crossfadeActive{false};
  double m_crossfadeProgress{0.0}, m_crossfadeOutgoingDisplayDuration{0.0};
  double m_crossfadeLength{0.0}, m_crossfadeIncomingDuration{0.0};
  QVariantMap m_crossfadeTrack;
  int m_crossfadeBitrate{0};
  quint64 m_nextRequest{0};
  QVariantMap m_preparedTrack;
  int m_preparedBitrate{0};
  bool m_preparedRetried{false};
  // "current\nprepared" ids whose preload failed; skipped until the pair changes.
  QString m_failedPreparedPair;
  QVariantMap m_track;
  QVariantList m_history, m_queue;
  QString m_queueLayout{QStringLiteral("upNext")};
  QVariantList m_bestMixOriginal, m_bestMixSortedQueue;
  bool m_djPlaylist{false}, m_bestMixSorted{false};
  QString m_error;
  QTimer m_errorTimer;
  QString m_playlistId, m_queueContinuation, m_queueError;
  QSet<QString> m_queuePages;
  quint64 m_queueRequest{0};
  int m_playlistLoaded{0};
  bool m_shuffleEnabled{false};
  QString m_repeatMode{QStringLiteral("off")};
  QVariantList m_orderedQueue, m_cyclePlayed;
  quint64 m_request{0}, m_generation{0};
  QElapsedTimer m_startupTimer;
  double m_lastPublishedPosition{0.0};
  bool m_reportedAudio{false}, m_loading{false}, m_retried{false};
  bool m_prepared{false}, m_suppressHistory{false};
  bool m_persistenceEnabled{true}, m_restoringPlayback{false};
  QTimer m_persistTimer, m_startupSave;
  void schedulePlaybackSave();
  bool m_youtubeHistoryEnabled{true};
  void loadNonMusicSkipMode();
  void pushHistory(const QVariantMap &track);
  void requestNonMusicSegments(const QString &trackId, const QString &videoId,
                               double durationSeconds);
  bool receiveNonMusicSegments(quint64 id, const QJsonValue &result);
  bool failedNonMusicSegments(quint64 id);
  QVariantMap nonMusicSegmentAt(double seconds) const;
  void skipSegment(const QVariantMap &segment);
  void autoSkipNonMusic(double positionSeconds);
  QString m_nonMusicSkipMode{QStringLiteral("button")};
  QHash<QString, QVariantList> m_skipSegments;
  QHash<quint64, QString> m_skipRequests;
  QString m_videoSourceTrackId;
  struct SoundtrackBlend {
    QMediaPlayer *player{nullptr};
    AudioStreamProxy *proxy{nullptr};
    QJsonObject album;
    QTimer timer;
    double offset{0};
    bool active{false}, mixing{false}, toVideo{false};
  } m_blend;
  bool blendSource(const QJsonObject &stream, double at, bool toVideo);
  void startBlend();
  void cancelBlend();
  void finishBlend();
  void failBlend();
  void resetSkipTiming(const QString &trackId);
  void prepareSourceSwitch(const QString &trackId, double position);
  QSet<QString> m_autoSkipped;
  QString m_historyVideoId, m_historyCpn;
  QJsonObject m_historyTracking;
  QHash<QString, QJsonObject> m_streamTracking;
  QHash<QString, QString> m_playbackVideoIds;
  QSet<quint64> m_historyRequests;
  double m_historyPosition{0.0};
  double m_historyReported{0.0};
  AnimatedArtworkService *m_animatedArtworkService{nullptr};
  QString m_animatedArtworkUrl;
  QString m_lastArtworkTrackId, m_animatedArtworkTrackId;
  quint64 m_artworkRequestId{0};
};
