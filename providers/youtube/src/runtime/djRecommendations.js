// SPDX-License-Identifier: AGPL-3.0-or-later

import { soundMatch, soundProfile } from './djSound.js';

const text = x => String(x || '').toLowerCase().replace(/[^\p{L}\p{N}]+/gu, ' ').trim();
const artist = t => text(String(t.artist || '').split(/,| & | x | feat\.? | ft\.? /i)[0]);
const key = t => artist(t) && text(t.title) ? artist(t) + '/' + text(t.title) : t.id;

// Spread the probes across the collection, preferring distinct artists in its dominant style.
export function representatives(rows) {
  const profile = soundProfile(rows);
  const similar = profile.specific ? rows.filter(row => soundMatch(profile, row).score >= .5) : rows;
  const pool = similar.length ? similar : rows;
  const picks = [];
  const artists = new Set();
  for (let i = 0; i < Math.min(5, pool.length); ++i) {
    const at = Math.floor(i * pool.length / Math.min(5, pool.length));
    const options = pool.slice(at).concat(pool.slice(0, at));
    const row = options.find(t => !artists.has(artist(t)) && !picks.includes(t)) ||
                options.find(t => !picks.includes(t));
    if (row) {
      artists.add(artist(row));
      picks.push(row);
    }
  }
  return picks.map(t => {
    const row = {};
    for (const k of ['id', 'title', 'artist', 'album', 'durationSeconds', 'genre', 'bpm', 'tempo', 'djBpm']) {
      if (typeof t[k] === 'string') row[k] = t[k].slice(0, 300);
      else if (Number.isFinite(t[k])) row[k] = t[k];
    }
    for (const k of ['genres', 'tags']) {
      if (Array.isArray(t[k])) row[k] = t[k].filter(x => typeof x === 'string').slice(0, 8).map(x => x.slice(0, 80));
    }
    return row;
  });
}

export function radioEvidence(pages) {
  const index = new Map();
  const direct = new Set(pages.filter(p => p.original).flatMap(p => p.rows.map(key)));
  for (const { rows, original, neighbor } of pages) {
    const visited = new Set();
    const overlap = original ? 0 : new Set(rows.slice(0, 15).map(key).filter(k => direct.has(k))).size;
    for (const [i, row] of rows.entries()) {
      const signature = key(row);
      if (visited.has(signature)) continue;
      visited.add(signature);
      const hit = index.get(signature) || { original: 0, current: 0, rank: 0 };
      if (original) hit.original++;
      else hit.current++;
      // Two distinct, source-linked radios can corroborate a sparsely tagged song.
      if (neighbor && overlap && i < 8) hit.neighbors = (hit.neighbors || 0) + 1;
      if ((overlap >= 3 && i < 8) || hit.neighbors >= 2) hit.nearby = true;
      hit.rank = Math.max(hit.rank, 1 / (1 + i / 9));
      index.set(signature, hit);
      index.set(row.id, hit);
    }
  }
  return row => index.get(row.id) || index.get(key(row)) || { original: 0, current: 0, rank: 0 };
}

// Radio connects songs with sparse metadata. A like is a preference, never proof of a stylistic match.
export function rankForSource({ candidates, originals, anchors, profile, evidence, pinned, limit, genreFilter }) {
  const sourceArtists = new Set(anchors.map(artist).filter(Boolean));
  const ranked = [];
  const selected = [];
  const seen = new Set();
  const counts = new Map();
  const recent = [];
  function take(row) {
    selected.push(row);
    const a = artist(row);
    if (a) counts.set(a, (counts.get(a) || 0) + 1);
    recent.unshift(a);
    recent.length = Math.min(3, recent.length);
  }
  if (pinned) {
    seen.add(key(pinned));
    take({ ...pinned, djFit: 1, djReason: 'Starting song' });
  }
  for (const row of candidates) {
    const signature = key(row);
    if (seen.has(signature)) continue;
    const home = row.djSource === 'playlist';
    const hit = evidence(row);
    const match = soundMatch(profile, originals.get(row.id) || row);
    const genre = genreFilter && row.mixStrength >= 2;
    const direct = hit.original > 0;
    const consensus = hit.original > 1;
    if (!home) {
      if (match.conflict) continue;
      const supported = match.sparse && (hit.nearby || (consensus && hit.rank >= .55));
      if (profile.specific && match.score < .5 && !(consensus && match.score >= .25) && !supported) continue;
      if (profile.remix && !profile.specific && match.score < .3 && !consensus) continue;
      if (!direct && !hit.nearby && match.score < .5 && !(genre && row.djLiked)) continue;
      if (!consensus && anchors.length >= 3 && !row.djLiked && hit.rank < .38 && match.score < .5) continue;
    }
    seen.add(signature);
    const related = direct ? .14 + .12 * hit.rank + (consensus ? .13 : 0) : 0;
    const fit = (home ? .72 : .28) + related + .36 * match.score +
      (hit.current ? .07 : 0) + (row.djLiked ? .055 : 0) + (genre ? .06 : 0) -
      (!home && sourceArtists.has(artist(row)) ? .065 : 0);
    const why = home ? 'From this playlist' : match.score >= .5 && match.reason ? match.reason :
      consensus ? 'Related to multiple tracks' : direct || hit.nearby ? 'Related to your selection' : row.mixGenre;
    ranked.push({ ...row, djFit: Math.min(1, fit), djReason: why });
  }

  ranked.sort((a, b) => b.djFit - a.djFit);
  // Reserve space for related discoveries without crowding out the source playlist.
  const original = ranked.filter(t => t.djSource === 'playlist');
  const related = ranked.filter(t => t.djSource !== 'playlist');
  const cap = Math.min(4, Math.max(2, Math.ceil(limit / 6)));
  let lastRelated;
  while (selected.length < limit && (original.length || related.length)) {
    const discovery = selected.length % 3 === 2;
    const groups = discovery ? [related, original] : [original, related];
    const group = groups.find(pool => pool.some(t => !recent.includes(artist(t)))) || groups.find(pool => pool.length);
    let i = group.findIndex(t => !recent.includes(artist(t)));
    // Alternate favorites and discoveries when both are close matches and respect artist spacing.
    if (group === related && i >= 0 && group[i].djSource === lastRelated) {
      const other = group.findIndex(t => t.djSource !== lastRelated && t.djFit >= group[i].djFit - .1 &&
        !recent.includes(artist(t)));
      if (other >= 0) i = other;
    }
    if (i < 0) i = group.findIndex(t => artist(t) !== recent[0]);
    const [next] = group.splice(Math.max(0, i), 1);
    if (next.djSource !== 'playlist' && (counts.get(artist(next)) || 0) >= cap) continue;
    if (group === related) lastRelated = next.djSource;
    take(next);
  }
  return selected;
}
