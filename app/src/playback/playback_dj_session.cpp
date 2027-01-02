// SPDX-License-Identifier: AGPL-3.0-or-later
#include "playback_controller.h"
#include "auth/auth_manager.h"
#include "autoplay_select.h"
#include "dj_identity.h"
#include "dj_audition_score.h"
#include "dj_ratings.h"
#include "playback_helpers.h"
#include "providers/youtube/youtube_provider.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSettings>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {

QString idOf(const QVariantMap &track) { return track.value("id").toString(); }

QString djProfile(const AuthManager *auth) {
  const auto id = auth->dataSyncId().trimmed();
  if (!id.isEmpty()) return id;
  const auto handle = auth->userHandle().trimmed().toCaseFolded();
  if (handle.isEmpty() && !auth->isSignedIn()) return QStringLiteral("local:guest");
  return handle;
}

QString ratingGroup(const QString &profile) {
  if (profile.isEmpty()) return {};
  const auto key = QCryptographicHash::hash(profile.toUtf8(), QCryptographicHash::Sha256).toHex();
  return "playback/djSessions/" + QString::fromLatin1(key) + "/";
}

QString pairKey(const QVariantMap &from, const QVariantMap &to) {
  return idOf(from) + '\n' + idOf(to);
}

QString artistOf(const QVariantMap &track) {
  static const QRegularExpression credit(
      QStringLiteral(",\\s+|\\s+(?:[\\[(]?(?:feat(?:uring)?|ft)\\.?|with|x|&|\\x{2022})\\s+"));
  auto name = track.value("artists").toStringList().value(0).trimmed();
  if (name.isEmpty()) name = track.value("artist").toString().trimmed();
  if (name.isEmpty()) name = track.value("subtitle").toString();
  return name.normalized(QString::NormalizationForm_KC).toCaseFolded().section(credit, 0, 0).simplified();
}

void removeContext(QVariantMap &track) {
  for (const auto key : {"djAnchors", "djSingleSong", "djGenres", "djReason", "djExcluded", "djConsidered",
                         "djAnalyzed", "djEntry", "djExit", "djPreviewRemix", "djMeasured", "djAlternates", "djBeatmatches", "djAssessed"})
    track.remove(key);
}

bool suggested(const QVariantMap &track) {
  return track.value("djSource") == "suggestion" && !track.value("djLiked").toBool();
}

bool usableTempo(double value) { return value >= 45. && value <= 240.; }

double tempoOf(const QVariantMap &track, const QVariantMap &edge) {
  const auto measured = edge.value("bpm").toDouble();
  if (usableTempo(measured)) return measured;
  for (const auto key : {"djBpm", "bpm", "tempo"}) {
    const double value = track.value(key).toDouble();
    if (usableTempo(value)) return value;
  }
  return 0.;
}

double tempoPreference(double from, double to) {
  if (!from || !to) return 0.;
  const auto octaves = std::abs(std::log2(from / to));
  const double difference = std::min(octaves, std::abs(octaves - 1.));
  return std::clamp(3. - 45. * difference, -3., 3.);
}

QVariantMap validatedEdge(const QVariantMap &raw) {
  const double bpm = raw.value("bpm").toDouble(), energy = raw.value("energy").toDouble();
  const double pulse = raw.value("pulse", -1.).toDouble();
  if ((bpm != 0 && !usableTempo(bpm)) || !(energy > 0 && energy <= 2.) || !(pulse >= 0 && pulse <= 1.)) return {};
  QVariantMap result{{"bpm", bpm}, {"energy", energy}, {"pulse", pulse}};
  for (const auto key : {"voice", "bass"}) {
    const double value = raw.value(key, -1.).toDouble();
    if (value >= 0 && value <= 1) result.insert(key, value);
  }
  const auto pitch = raw.value("pitch").toList();
  if (pitch.size() == 12 && std::all_of(pitch.cbegin(), pitch.cend(), [](const QVariant &v) {
        return v.toDouble() >= 0 && v.toDouble() <= 1.;
      })) result.insert("pitch", pitch);
  return result;
}

// Use the actual lead-out and post-join measurements, never an entire song average.
double continuity(const QVariantMap &exit, const QVariantMap &entry) {
  if (exit.isEmpty() || entry.isEmpty()) return 0.;
  const double delta = 20. * std::log10(entry.value("energy").toDouble() / exit.value("energy").toDouble());
  const double missingPulse = std::max(0., exit.value("pulse").toDouble() - entry.value("pulse").toDouble());
  const double voices = std::min(exit.value("voice").toDouble(), entry.value("voice").toDouble());
  const double bassDrop = entry.contains("bass") ? std::max(0., exit.value("bass").toDouble()
                                                           - entry.value("bass").toDouble() - .15) : 0.;
  const auto a = exit.value("pitch").toList(), b = entry.value("pitch").toList();
  double clash = 0;
  if (a.size() == 12 && b.size() == 12)
    for (int i = 0; i < 12; ++i)
      clash += a[i].toDouble() * (b[(i+1)%12].toDouble() + b[(i+11)%12].toDouble() - b[i].toDouble());
  return .6 - 2.5 * missingPulse - std::clamp((-delta - 2.) * .28, 0., 3.)
            - std::clamp((delta - 5.) * .12, 0., 1.) - 2.3 * voices - 1.5 * bassDrop
            - std::clamp(clash, 0., 1.);
}

bool song(const QVariantMap &track) {
  const auto kind = track.value("type").toString();
  return (kind == "song" || kind == "track" || kind == "video") &&
         !idOf(track).trimmed().isEmpty() && !isAppleTrack(track);
}

double relevance(const QVariantMap &candidate) {
  const double fit = candidate.value("djFit").toDouble();
  const double like = candidate.value("djLiked").toBool() || candidate.value("djSource") == "liked" ? .15 : 0.;
  return (std::isfinite(fit) ? 9. * std::clamp(fit, 0., 1.) : 0.) + like;
}

double repeatPenalty(const QStringList &recentArtists, const QString &artist) {
  const auto repeat = artist.isEmpty() ? -1 : recentArtists.indexOf(artist);
  return repeat < 0 ? 0. : repeat == 0 ? 5. : repeat == 1 ? 2. : .8;
}

double handoff(const QVariantMap &votes, const QVariantMap &a, const QVariantMap &exit,
               const QVariantMap &b, const QVariantMap &entry) {
  const int rating = votes.value(pairKey(a, b), 3).toInt();
  return .6 * (rating - 3) + tempoPreference(tempoOf(a, exit), tempoOf(b, entry))
        + continuity(exit, entry);
}
} // namespace

void DjSession::open(const QString &profile) {
  const auto group = ratingGroup(profile);
  if (group != settingsGroup) resetFeedback();
  settingsGroup = group;
  if (group.isEmpty()) {
    votes.clear();
    edges.clear();
    return;
  }
  QSettings settings;
  votes = djratings::readRatings(settings, settingsGroup);
  edges = settings.value(settingsGroup + "edges").toMap();
}

QVariantMap DjSession::choose(const QVariantList &recent) const {
  const auto previous = recent.constLast().toMap();
  const auto exit = validatedEdge(edges.value("exit/" + idOf(previous)).toMap());
  QStringList recentArtists;
  for (auto it = recent.crbegin(); it != recent.crend() && recentArtists.size() < 4; ++it)
    recentArtists.append(artistOf(it->toMap()));
  QVariantMap choice;
  double best = -std::numeric_limits<double>::infinity();
  for (const auto &entry : pool) {
    const auto candidate = entry.toMap();
    const auto artist = artistOf(candidate);
    const auto entryEdge = validatedEdge(edges.value("entry/" + idOf(candidate)).toMap());
    const double score = relevance(candidate) + handoff(votes, previous, exit, candidate, entryEdge)
                         - repeatPenalty(recentArtists, artist);
    // Preserve the service's relevance order for ties.
    if (score > best) {
      choice = candidate;
      best = score;
    }
  }
  return choice;
}

// Compare both directions for every pair in the shortlist. Prefer a good way out as well as a good way in.
QVariantList DjSession::sequence(const QVariantMap &first) const {
  struct Song {
    QVariantMap track, entry, exit;
    QString artist;
    double fit;
  };
  QList<Song> songs;
  const auto add = [&](const QVariantMap &t) {
    songs.append(Song{t, validatedEdge(edges.value("entry/" + idOf(t)).toMap()),
                        validatedEdge(edges.value("exit/" + idOf(t)).toMap()), artistOf(t), relevance(t)});
  };
  add(first);
  for (const auto &row : pool) add(row.toMap());
  const int n = int(songs.size());
  QList<double> transitions(n*n, 0.);
  for (int i = 0; i < n; ++i)
    for (int j = 1; j < n; ++j)
      if (i != j) transitions[i*n+j] = handoff(votes, songs[i].track, songs[i].exit,
                                                songs[j].track, songs[j].entry);
  QVariantList ordered{first};
  QList<int> unused;
  for (int j = 1; j < n; ++j) unused.append(j);
  int from = 0;
  QStringList recent;
  while (!unused.isEmpty()) {
    recent.prepend(songs[from].artist);
    if (recent.size() > 4) recent.removeLast();
    int pick = unused.first();
    double best = -std::numeric_limits<double>::infinity();
    for (int to : std::as_const(unused)) {
      double onward = unused.size() == 1 ? 0. : -4.;
      for (int next : std::as_const(unused)) {
        if (next == to) continue;
        const bool same = !songs[to].artist.isEmpty() && songs[to].artist == songs[next].artist;
        onward = std::max(onward, transitions[to*n+next] - (same ? 2. : 0.));
      }
      const double score = songs[to].fit + transitions[from*n+to] + .36 * onward
                           - repeatPenalty(recent, songs[to].artist);
      if (score > best) { best = score; pick = to; }
    }
    ordered.append(songs[pick].track);
    unused.removeOne(pick);
    from = pick;
  }
  return ordered;
}

void DjSession::complete(const AuthManager *auth) {
  if (pending.isEmpty() || (!active && !pending.value("playlist").toBool()) ||
      (auth && auth->accountSwitching())) {
    resetFeedback();
    return;
  }
  if (!active && auth) {
    const auto profile = ratingGroup(djProfile(auth));
    if (settingsGroup != profile) {
      settingsGroup = profile;
      votes = profile.isEmpty() ? QVariantMap{} : djratings::readRatings(QSettings(), profile);
    }
  }
  transition = std::exchange(pending, {});
  const auto from = transition.value("from").toMap(), to = transition.value("to").toMap();
  transition.insert("completedAtMs", QDateTime::currentMSecsSinceEpoch());
  transition.insert("id", QUuid::createUuid().toString(QUuid::WithoutBraces));
  const auto key = pairKey(from, to);
  transition.insert("vote", votes.value(key, 0));
  transition.insert("factors", djratings::readFactors(settingsGroup, key));
  if (!active) return;
  const auto exit = validatedEdge(transition.take("djExit").toMap());
  const auto entry = validatedEdge(transition.take("djEntry").toMap());
  if (!exit.isEmpty()) edges.insert("exit/" + idOf(from), exit);
  if (!entry.isEmpty()) edges.insert("entry/" + idOf(to), entry);
  if (!settingsGroup.isEmpty() && (!exit.isEmpty() || !entry.isEmpty()))
    QSettings().setValue(settingsGroup + "edges", edges);
}

bool DjSession::avoidStemExchange(const AuthManager *auth, const QString &pair) const {
  if (auth && auth->accountSwitching()) return false;
  const auto group = active || !auth ? settingsGroup : ratingGroup(djProfile(auth));
  if (group.isEmpty()) return false;
  const auto ratings = QSettings().value(group + "ratingDetails").toMap();
  const auto record = ratings.value(pair).toMap();
  const auto vote = record.value("vote");
  const auto method = record.value("voteMethod", record.value("method"));
  return method == "stem_exchange" && vote.typeId() == QMetaType::Int &&
         (vote.toInt() == 1 || vote.toInt() == 2);
}

bool DjSession::rate(int vote) {
  if ((!active && !transition.value("playlist").toBool()) || transition.isEmpty() ||
      vote < 0 || vote > 5 || vote == transition.value("vote").toInt()) return false;
  const auto key = pairKey(transition.value("from").toMap(), transition.value("to").toMap());
  if (vote == 0) votes.remove(key);
  else votes.insert(key, vote);
  transition.insert("vote", vote);
  if (!settingsGroup.isEmpty()) {
    djratings::saveRatings(settingsGroup, votes);
    djratings::saveDetails(settingsGroup, key, transition, true);
  }
  return true;
}

bool DjSession::rateFactor(const QString &transitionId, const QString &factor, int score) {
  if ((!active && !transition.value("playlist").toBool()) || transitionId.isEmpty() ||
      transitionId != transition.value("id").toString() || !djratings::isFactor(factor) ||
      score < 0 || score > 5) return false;
  auto factors = transition.value("factors").toMap();
  if (factors.value(factor).toInt() == score) return false;
  if (score == 0) factors.remove(factor);
  else factors.insert(factor, score);
  transition.insert("factors", factors);
  const auto key = pairKey(transition.value("from").toMap(), transition.value("to").toMap());
  if (!settingsGroup.isEmpty()) djratings::saveDetails(settingsGroup, key, transition, false);
  return true;
}

void PlaybackController::rateDjTransition(int vote) {
  if (m_auth->accountSwitching()) return;
  if (!djSessionActive() && (!djMixes() || m_dj.settingsGroup != ratingGroup(djProfile(m_auth)))) return;
  if (m_dj.rate(vote)) emit djSessionChanged();
}

void PlaybackController::rateDjFactor(const QString &transitionId, const QString &factor, int score) {
  if (m_auth->accountSwitching() || (!djSessionActive() && !djMixes()) ||
      m_dj.settingsGroup.isEmpty() || m_dj.settingsGroup != ratingGroup(djProfile(m_auth))) return;
  if (m_dj.rateFactor(transitionId, factor, score)) emit djSessionChanged();
}

QVariantList PlaybackController::djPreviewOrder(const QVariantList &tracks) const {
  djidentity::Songs unique;
  DjSession preview;
  preview.open(djProfile(m_auth));
  for (const auto &item : tracks) {
    if (preview.pool.size() >= 100) break;
    auto track = item.toMap();
    const auto id = idOf(track);
    if (!song(track) || m_provider->unavailable(track) ||
        (m_slop.skips() && m_slop.isFlagged(id))) continue;
    if (!unique.insert(track)) continue;
    for (bool incoming : {false, true}) {
      const auto key = (incoming ? "entry/" : "exit/") + id;
      auto edge = validatedEdge(track.value(incoming ? "djEntry" : "djExit").toMap());
      if (edge.isEmpty()) edge = validatedEdge(preview.edges.value(key).toMap());
      if (!edge.isEmpty()) {
        preview.edges.insert(key, edge);
        track.insert("djMeasured", true);
      }
    }
    preview.pool.append(track);
  }
  if (preview.pool.isEmpty()) return {};
  // Keep the starting song and its session context together. Score only the remaining slots.
  auto first = preview.pool.takeFirst().toMap();
  const auto origin = tracks.constFirst().toMap();
  if (idOf(first) != idOf(origin)) {
    if (origin.value("djSingleSong").toBool()) return {};
    for (const auto key : {"djAnchors", "djGenres", "djConsidered"})
      if (origin.contains(key)) first.insert(key, origin.value(key));
  }
  return preview.sequence(first);
}

QVariantList PlaybackController::djSessionTracks() const {
  if (!djSessionActive()) return {};
  auto tracks = m_cyclePlayed;
  if (!m_track.isEmpty()) tracks.append(m_track);
  tracks.append(m_queue);
  return sanitizeTrackList(tracks, 10000);
}

bool PlaybackController::startDjSession(const QVariantList &tracks, bool discover, bool frozen) {
  djbeat::Selection selection;
  selection.requireStems = !frozen && djbeat::canSeparate();
  return startPreparedDjSession(tracks, discover, frozen, 0, {}, selection);
}

bool PlaybackController::startPreparedDjSession(const QVariantList &tracks, bool discover, bool frozen, int verified,
                                                const QSet<QString> &previewed, const djbeat::Selection &selection) {
  if (remoteActive() || m_auth->accountSwitching() || m_crossfadeActive || m_blend.active || tracks.isEmpty())
    return false;
  const auto origin = tracks.constFirst().toMap();
  const bool single = !frozen && origin.value("djSingleSong").toBool();
  QSet<QString> seen;
  djidentity::Songs unique;
  if (!frozen) {
    const auto excluded = origin.value("djExcluded").toStringList();
    for (const auto &id : excluded) seen.insert(id);
  }
  QVariantList valid;
  const bool online = m_auth->isSignedIn() && !offlineMode();
  for (const auto &item : tracks) {
    auto track = sanitizeTrack(item.toMap());
    if (!song(track) || m_provider->unavailable(track) ||
        (m_slop.skips() && m_slop.isFlagged(idOf(track))) ||
        (!online && !local::isLocalTrack(track) && downloadedFileFor(track).isEmpty())) continue;
    if (!frozen) {
      if (seen.contains(idOf(track)) || (!discover && suggested(track))) continue;
      seen.insert(idOf(track));
      if (!unique.insert(track)) continue;
    }
    track.remove("autoplayGenerated");
    track.remove("djExplicitReplay");
    removeContext(track);
    track.remove("djFit");
    valid.append(track);
    if (valid.size() >= 10000) break;
  }
  if (valid.isEmpty()) return false;
  const auto first = valid.takeFirst().toMap();
  if (single && idOf(first) != idOf(origin)) return false;
  // Only the library can supply a measured prefix. Filtering must never splice two unrelated edges.
  if (verified < 0 || verified > valid.size() || (verified && (frozen || idOf(first) != idOf(origin)))) return false;
  djbeat::Plans accepted;
  for (int i = 0; i < verified; ++i) {
    const auto next = valid.at(i).toMap();
    if (selection.requireStems) {
      const auto from = i ? valid.at(i - 1).toMap() : first;
      const auto key = pairKey(from, next);
      const auto plan = selection.plans.constFind(key);
      if (plan == selection.plans.cend() || plan->from != idOf(from) || plan->to != idOf(next) ||
          plan->quality != youtubeQuality() || plan->intensity != m_adaptiveMix.intensity() ||
          !djbeat::confirmedStem(plan->header) || !djbeat::validRender(plan->header, plan->pcm, plan->outgoingDuration, plan->incomingDuration))
        return false;
      accepted.insert(key, *plan);
    }
    if (idOf(next) != idOf(tracks.at(i + 1).toMap()) ||
        autoplay::isSameSong(i ? valid.at(i - 1).toMap() : first, next)) return false;
  }
  {
    QScopedValueRollback<bool> switching(m_switchingTrack, true);
    cancelQueueLoading();
    cancelAutoplay();
    m_bestMix.resetSession();
    clearBestMixOrder();
    clearPreparedTrack();
    m_dj.resetFeedback();
    m_dj.active = true;
    m_dj.discover = discover && !frozen;
    m_dj.frozen = frozen;
    if (!frozen) {
      m_dj.requireStems = selection.requireStems;
      m_dj.prepared = std::move(accepted);
      const auto tail = verified ? valid.at(verified - 1).toMap() : first;
      for (const auto &key : selection.tried)
        if (key.startsWith(idOf(tail) + '\n')) m_dj.stemTried.insert(key);
      m_dj.refillContext = {
          {"djAnchors", sanitizeTrackList(origin.value("djAnchors").toList(), 5)},
          {"djSingleSong", single}, {"djGenres", origin.value("djGenres").toStringList().mid(0, 3)}};
      m_dj.seen = std::move(seen);
      m_dj.pool = valid.mid(verified);
      valid = valid.mid(0, verified);
      QVariantList alternates;
      for (const auto &item : origin.value("djAlternates").toList())
        if (unique.insert(item.toMap())) alternates.append(item);
      addDjCandidates(alternates);
      // Continue widening from the preview. Keep measured tracks available as bridges after a match.
      if (!verified && !previewed.isEmpty() && idOf(first) == idOf(origin)) {
        for (const auto &item : std::as_const(m_dj.pool)) {
          const auto id = idOf(item.toMap());
          if (previewed.contains(id)) m_dj.checked.insert(id);
        }
        std::stable_partition(m_dj.pool.begin(), m_dj.pool.end(), [this](const QVariant &item) {
          return !m_dj.checked.contains(idOf(item.toMap()));
        });
        int remaining = int(m_dj.checked.size());
        while (m_dj.breadth < 4 && remaining >= m_dj.sampleSize()) {
          remaining -= m_dj.sampleSize();
          ++m_dj.breadth;
        }
      }
      m_dj.status = verified ? tr("%1 verified up next · Looking for more").arg(verified)
                             : tr("Checking candidates for early beatmatches…");
      if (m_dj.requireStems)
        m_dj.status = verified ? tr("%1 stem mix ready · Looking for more").arg(verified)
                               : tr("Checking songs for a stem mix…");
      qInfo() << "Playback: DJ session started | prepared stem mixes" << m_dj.prepared.size()
              << "| verified up next" << verified << "| pool" << m_dj.pool.size();
    }
    m_dj.savedShuffle = std::exchange(m_shuffleEnabled, false);
    m_dj.savedRepeat = std::exchange(m_repeatMode, QStringLiteral("off"));
    m_dj.open(djProfile(m_auth));
    m_autoplaySuppressed.clear();
    m_history.clear();
    m_cyclePlayed.clear();
    m_queue = std::move(valid);
    m_orderedQueue = m_queue;
    m_adaptiveMix.setDjMode(true);
  }
  {
    QScopedValueRollback<bool> noHistory(m_suppressHistory, true);
    startTrack(first);
  }
  refillDjQueue();
  emit historyChanged();
  emit queueChanged();
  emit djSessionChanged();
  return true;
}

void PlaybackController::stopDjSession() {
  if (!djSessionActive()) return;
  m_bestMix.resetSession();
  m_repeatMode = m_dj.savedRepeat;
  m_shuffleEnabled = m_dj.savedShuffle;
  m_dj = {};
  m_waitingForAutoplay = false;
  m_adaptiveMix.setDjMode(djMixes());
  emit djSessionChanged();
  emit stateChanged();
  updateSystemMedia();
}
