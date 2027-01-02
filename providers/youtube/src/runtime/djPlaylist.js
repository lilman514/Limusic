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

import { createBrowseRequest, loadSearch, loadUpNext, playlistPage } from './catalog.js';

import { soundMatch, soundProfile } from './djSound.js';
import { representatives, radioEvidence, rankForSource } from './djRecommendations.js';

const styles = {
  Nightcore: /\bnight[ -]?core\b/i,
  Hardstyle: /\bhard[ -]?style\b/i,
  House: /\bhouse\b/i,
  Techno: /\btechno\b/i,
  Trance: /\btrance\b/i,
  'Drum & bass': /\b(dnb|d&b|drum (?:and|&) bass)\b/i,
  Disco: /\bdisco\b/i,
  'Hip-hop': /\b(hip[ -]?hop|rap)\b/i,
  'R&B': /\b(r&b|rnb|rhythm and blues)\b/i,
  Pop: /\bpop\b/i,
  Rock: /\brock\b/i,
  Reggaeton: /\breggaet[oó]n\b/i
};

const norm = value => String(value || '').toLowerCase().replace(/[^\p{L}\p{N}]+/gu, ' ').trim();
const signature = t => norm(t.artist) && norm(t.title) ? norm(t.artist) + '/' + norm(t.title) : t.id;
const eligible = t => /^[\w-]{11}$/.test(t?.id) && !t.unplayable &&
  (!t.type || ['track', 'song', 'video'].includes(t.type)) && t.durationSeconds >= 45 &&
  t.durationSeconds <= 900 && !/\b(podcast|interview|skit|full album|live set|dj set|tutorial)\b/i.test(t.title);

async function searchEdits(query, session, filters = ['songs', 'videos']) {
  const pages = await Promise.allSettled(filters.map(filter =>
    loadSearch({ query, filter, session, guest: true })));
  return pages.flatMap(page => (page.value?.sections || []).flatMap(s => s.items || []));
}

function streamingRow(t) {
  const row = { id: t.id, type: t.type || 'song' };
  for (const key of ['title', 'artist', 'artists', 'artistBrowseIds', 'album', 'albumId', 'duration',
    'durationSeconds', 'thumbnail', 'musicVideoType', 'isAudioOnly', 'isUpload', 'explicit', 'year', 'bpm', 'tempo', 'djBpm']) {
    if (t[key] != null) row[key] = t[key];
  }
  return row;
}

async function referenceTracks(genre, session) {
  const results = await loadSearch({ query: genre + ' hits', filter: 'playlists', guest: true, session });
  const lists = results.sections.flatMap(section => section.items)
    .filter(item => styles[genre].test(item.title) && item.browseId).slice(0, 3);
  const browse = createBrowseRequest(session, { guest: true, allowGuestResponse: true });
  const pages = await Promise.allSettled(lists.map(async item => {
    const browseId = item.browseId.startsWith('VL') ? item.browseId : 'VL' + item.browseId;
    return playlistPage(await browse({ browseId })).tracks;
  }));
  return pages.flatMap(page => page.value || []);
}

// Multiple releases by the same artist supply weaker evidence than a track match.
function indexGenre(genre, tracks) {
  const songs = new Set();
  const artists = new Map();
  for (const t of tracks.filter(eligible)) {
    songs.add(t.id);
    songs.add(signature(t));
    const artist = norm(t.artist);
    if (!artist) continue;
    if (!artists.has(artist)) artists.set(artist, new Set());
    artists.get(artist).add(norm(t.title));
  }
  return t => {
    const tags = [t.genre, ...(Array.isArray(t.genres) ? t.genres : [])].filter(Boolean);
    if (tags.length) return tags.some(tag => styles[genre].test(tag)) ? 3 : 0;
    if (songs.has(t.id) || songs.has(signature(t))) return 3;
    const mixTitle = text => styles[genre].test(text) && /\b(mix|remix|edit|version|hits|essentials)\b/i.test(text);
    if (mixTitle(t.album) || mixTitle(t.title)) return 2;
    return artists.get(norm(t.artist))?.size >= 2 ? 1 : 0;
  };
}

// Read at most two pages directly. Opening a full playlist would prefetch
// further pages and compete with playback during live refills.
async function likedTracks(session, limit, continuation) {
  const browse = createBrowseRequest(session);
  const page = playlistPage(await browse(continuation ? { continuation } : { browseId: 'VLLM' }));
  if (!page.continuation || page.continuation === continuation || page.tracks.length >= limit) return page;
  try {
    const more = playlistPage(await browse({ continuation: page.continuation }), page.tracks.length);
    return { tracks: page.tracks.concat(more.tracks),
      continuation: more.continuation === page.continuation ? '' : more.continuation };
  } catch {
    return page;
  }
}

function shuffle(pool) {
  for (let i = pool.length - 1; i > 0; --i) {
    const j = Math.floor(Math.random() * (i + 1));
    [pool[i], pool[j]] = [pool[j], pool[i]];
  }
}

// Rotate sources and, when possible, keep two other artists between repeats.
function interleave(pools, limit) {
  const selected = [];
  const recent = [];
  while (selected.length < limit) {
    const before = selected.length;
    for (const pool of pools) {
      if (!pool.length || selected.length >= limit) continue;
      const index = pool.findIndex(t => !recent.includes(norm(t.artist)));
      const [song] = pool.splice(Math.max(0, index), 1);
      selected.push(song);
      recent.push(norm(song.artist));
      if (recent.length > 2) recent.shift();
    }
    if (selected.length === before) break;
  }
  return selected;
}

// Keep at least one radio tied to the source. A neighboring radio must still earn its place.
function refillReferences({ anchors, seed, pages, likedRows, edits, profile, matchers, round, breadth, singleSong }, count) {
  const direct = pages.filter(page => page.original).flatMap(page => page.rows).filter(eligible);
  const related = new Set(direct.map(t => t.id));
  const blocked = new Set([...anchors, seed].map(t => t.id));
  const options = [];
  for (const t of [...likedRows, ...direct, ...edits]) {
    if (!eligible(t) || blocked.has(t.id) || blocked.has(signature(t))) continue;
    if (matchers.length && !matchers.some(score => score(t))) continue;
    const match = soundMatch(profile, t);
    if (match.conflict || (profile.specific && match.score < .5) ||
        (profile.remix && match.score < .3) || (!related.has(t.id) && match.score < .5)) continue;
    blocked.add(t.id);
    blocked.add(signature(t));
    options.push(t);
  }
  const other = options.filter(t => !anchors.some(a => norm(a.artist) === norm(t.artist)));
  const pool = (other.length ? other : options).slice(0, 16 + breadth * 12);
  if (!pool.length) return [];
  // Even a song already ruled out for this transition can have useful neighbors.
  const skipFirst = singleSong && !likedRows.includes(pool[0]);
  const start = (round * count + (skipFirst ? 1 : 0)) % pool.length;
  const rotated = pool.slice(start).concat(pool.slice(0, start));
  const artists = new Set();
  const picks = [];
  for (const t of rotated) {
    const artist = norm(t.artist);
    if (artist && artists.has(artist)) continue;
    artists.add(artist);
    picks.push(t);
    if (picks.length >= count) break;
  }
  return picks;
}

export async function djCandidates(payload = {}, references = referenceTracks, radio = loadUpNext,
                                   readLikes = likedTracks, lookup = searchEdits) {
  const { session, discover, seed } = payload;
  const tracks = Array.isArray(payload.tracks) ? payload.tracks : [];
  const limit = Math.max(2, Math.min(100, Math.floor(Number(payload.limit)) || 50));
  const genres = [...new Set(payload.genres || [])].filter(g => Object.hasOwn(styles, g)).slice(0, 3);
  if (payload.genres?.length && !genres.length) return [];
  const seeded = /^[\w-]{11}$/.test(seed?.id);
  const rotating = seeded && Number.isSafeInteger(payload.djRound) && payload.djRound >= 0;
  const round = rotating ? payload.djRound : 0;
  const breadth = rotating && Number.isInteger(payload.djBreadth) ? Math.max(0, Math.min(4, payload.djBreadth)) : 0;
  const useLikes = (payload.includeLikes ?? !tracks.length) && (!round || Boolean(payload.continuation));
  if (seeded && !tracks.length && !discover && !useLikes)
    return payload.withContinuation ? { tracks: [], continuation: '' } : [];
  const ceiling = seeded ? (rotating ? 100 : limit) : Math.min(100, limit + Math.min(limit, 32));
  const candidateLimit = Math.max(limit, Math.min(ceiling, Math.floor(Number(payload.candidateLimit)) || limit));
  const first = payload.singleSong && !seeded ? tracks[0] : null;
  if (payload.singleSong && !seeded && !/^[\w-]{11}$/.test(first?.id)) return [];
  const source = seeded ? (Array.isArray(payload.anchors) ?
    payload.anchors.slice(0, 5).filter(t => /^[\w-]{11}$/.test(t?.id)) : []) :
    first ? [first] : tracks.filter(eligible);
  if (rotating && !source.length && (discover || payload.singleSong)) source.push(seed);
  const anchored = source.length > 0;
  if (tracks.length && !anchored) return [];
  const profile = soundProfile(source);
  const anchors = representatives(source);
  const baseWidth = rotating && anchors.length < 4 ? 1 : 2;
  const width = !seeded ? 5 : Math.min(3, baseWidth + Math.floor(breadth / 2));
  const offset = seeded && anchors.length ? (seed.id.charCodeAt(0) + round * baseWidth) % anchors.length : 0;
  const rotated = anchors.slice(offset).concat(anchors.slice(0, offset));
  const probes = [...new Map(rotated.map(t => [t.id, t])).values()].slice(0, width);
  // Probe the live queue tail alongside the rotating source radios. It shares the round's probe budget.
  if (seeded && !probes.some(t => t.id === seed.id)) probes.push(seed);
  const relatedRows = async () => {
    const pages = await Promise.allSettled(probes.map(async t => ({
      original: anchors.some(a => a.id === t.id),
      rows: await radio({ session, videoId: t.id })
    })));
    return pages.flatMap(p => Array.isArray(p.value?.rows) ? [p.value] : []);
  };
  const editSearch = () => {
    if (!discover || !profile.query) return [];
    if (!seeded) return lookup(profile.query, session);
    if (breadth < 2) return [];
    const variants = profile.variant === 'brazilian' ? ['montagem', 'funk', 'ultrafunk', 'batidao'] :
      ['club mix', 'extended mix', 'dance edit', 'bootleg'];
    return lookup(profile.query + ' ' + variants[round % variants.length], session, [round % 2 ? 'videos' : 'songs']);
  };
  const [library, related, edits, ...catalog] = await Promise.allSettled([
    useLikes ? readLikes(session, Math.max(rotating ? candidateLimit : limit, 40), payload.continuation) : [],
    discover ? relatedRows() : [],
    editSearch(),
    ...genres.map(g => references(g, session))
  ]);
  if (library.status === 'rejected' && !tracks.length && !related.value?.some(page => page.rows.length) &&
      !edits.value?.length) {
    throw new Error('Could not load Liked Songs from YouTube Music. Check your connection and sign-in.');
  }
  const likedRows = library.value?.tracks || library.value || [];
  const considered = new Set();
  const select = pools => {
    const songs = pools.length === 1 ? pools[0] : interleave(pools, candidateLimit);
    if (!seeded && songs.length) songs[0].djConsidered = Math.max(songs.length, considered.size);
    if (!payload.withContinuation) return songs;
    const next = library.value?.continuation || '';
    return { tracks: songs, continuation: next === payload.continuation ? '' : next };
  };
  const liked = new Set(likedRows.flatMap(t => [t.id, signature(t)]));
  const shelves = catalog.map(result => result.value || []);
  const matchers = shelves.map((pool, i) => indexGenre(genres[i], pool));
  const seen = new Set(seeded ? [seed.id, signature(seed)] : []);
  if (seeded && Array.isArray(payload.excludeIds)) {
    for (const id of payload.excludeIds.slice(0, 512)) seen.add(id);
  }
  const originals = new Map();

  function candidates(rows, source) {
    const result = [];
    for (const t of rows) {
      if (!eligible(t) || seen.has(t.id)) continue;
      const key = signature(t);
      if (seen.has(key)) continue;
      considered.add(t.id);
      const scores = matchers.map(score => score(t));
      const strength = Math.max(0, ...scores);
      if (genres.length && !strength) continue;
      seen.add(t.id);
      seen.add(key);
      originals.set(t.id, t);
      const djLiked = liked.has(t.id) || liked.has(key);
      result.push({ ...streamingRow(t), djSource: source, djLiked,
        ...(genres.length ? { djGenres: genres } : {}),
        mixGenre: genres[scores.indexOf(strength)] || t.genre || '',
        mixStrength: strength, suggestion: source === 'suggestion' });
    }
    if (useLikes && !anchored) shuffle(result);
    return result.sort((a, b) => b.mixStrength - a.mixStrength);
  }

  const pages = related.value || [];
  const extraProbes = Math.min(1 + breadth, Math.min(5, 3 + breadth) - probes.length);
  if (discover && (first || (rotating && extraProbes > 0))) {
    const neighbors = rotating ? refillReferences({ anchors, seed, pages, likedRows, edits: edits.value || [],
      profile, matchers, round, breadth, singleSong: payload.singleSong }, extraProbes) :
      pages.flatMap(page => page.rows).filter(eligible).filter(t => {
      const match = soundMatch(profile, t);
      return t.id !== first.id && norm(t.artist) !== norm(first.artist) &&
        !match.conflict && (!profile.specific || match.score >= .5);
    }).slice(0, 1);
    const more = await Promise.allSettled(neighbors.map(t => radio({ session, videoId: t.id })));
    for (const page of more) {
      if (Array.isArray(page.value)) pages.push({ original: false, rows: page.value, neighbor: breadth > 0 });
    }
  }
  const radioRows = pages.flatMap(page => page.rows);
  if (seeded) {
    for (const t of [...tracks, ...likedRows, ...radioRows, ...(edits.value || [])]) {
      if (seen.has(t?.id)) seen.add(signature(t));
    }
  }
  if (first) {
    considered.add(first.id);
    seen.add(first.id);
    seen.add(signature(first));
  }
  const playlist = candidates(tracks, 'playlist');
  const favorites = candidates(likedRows, 'liked');
  if (!discover && !anchored) return select([playlist, favorites, playlist]);

  // Never reintroduce a library row via a different album version or radio.
  for (const t of [...tracks, ...likedRows]) {
    if (t?.id) {
      seen.add(t.id);
      seen.add(signature(t));
    }
  }
  const referencesPool = shelves.flat().filter(eligible);
  if (anchored) {
    const pinned = first && { ...streamingRow(first), djLiked: liked.has(first.id) || liked.has(signature(first)),
      djSource: 'playlist', suggestion: false };
    const extra = discover ? candidates([...radioRows, ...(edits.value || [])], 'suggestion') : [];
    const ranked = rankForSource({ candidates: [...playlist, ...favorites, ...extra], originals, anchors,
      profile, evidence: radioEvidence(pages), pinned, limit: candidateLimit, genreFilter: genres.length > 0 });
    if (!seeded && ranked.length) {
      ranked[0].djAnchors = anchors;
      ranked[0].djSingleSong = Boolean(first);
      ranked[0].djGenres = genres;
    }
    return select([ranked]);
  }
  if (!seeded) {
    const seeds = favorites.slice(0, 3);
    const results = await Promise.allSettled(seeds.map(t => radio({ session, videoId: t.id })));
    const options = results.map((page, i) => ({ track: seeds[i], rows: (page.value || []).filter(eligible) }))
      .filter(p => p.rows.length);
    const extra = candidates(options.flatMap(p => p.rows), 'suggestion');
    let best = null, bestScore = -1;
    for (const { track, rows } of options) {
      const raw = originals.get(track.id);
      const radioProfile = soundProfile([raw]);
      const start = representatives([raw]);
      const evidence = radioEvidence([{ original: true, rows }]);
      const ranked = rankForSource({ candidates: [...favorites, ...extra], originals,
        anchors: start, profile: radioProfile, evidence,
        pinned: track, limit: candidateLimit, genreFilter: genres.length > 0 });
      if (ranked.length < 2) continue;
      // Count only distinct, compatible likes shared with this radio. Reward a usable run across artists.
      const next = ranked.slice(1, limit);
      const overlap = next.filter(t => t.djLiked && evidence(t).original).length;
      const artists = new Set(next.map(t => norm(t.artist)).filter(Boolean));
      const fit = next.reduce((sum, t) => sum + t.djFit, 0);
      const score = .5 * Math.log2(1 + overlap) + (fit + artists.size) / (limit - 1);
      if (score > bestScore) {
        bestScore = score;
        ranked[0].djAnchors = start;
        best = ranked;
      }
    }
    return best ? select([best]) : select([favorites, favorites]);
  }
  const picks = candidates(radioRows, 'suggestion').concat(candidates(referencesPool, 'suggestion'));
  return select([picks, favorites, picks]);
}
