// SPDX-License-Identifier: AGPL-3.0-or-later
import assert from 'node:assert/strict';
import test from 'node:test';
import { djCandidates } from '../src/runtime/djPlaylist.js';

const track = (id, title, artist, genre = '') => ({
  id: String(id).padStart(11, '0'), title, artist, genre, type: 'song', durationSeconds: 180
});
const empty = async () => [];
const seed = track(1, 'Signal (House Remix)', 'The Weeknd');
const fresh = track(2, 'August (House Edit)', 'SZA');
const unrelated = track(3, 'Country Morning', 'City', 'country');
const favorite = track(4, 'Evening (Deep House Remix)', 'Kehlani');
const same = track(5, 'Album Cut', 'The Weeknd');
const cut = track(6, 'Quiet (Acoustic Version)', 'SZA');
const base = { tracks: [seed], singleSong: true, discover: true, includeLikes: true };

test('single-song radio keeps the selected version first and selects related edits across artists', async () => {
  const calls = [];
  const radio = async ({ videoId }) => {
    calls.push(videoId);
    return videoId === seed.id ? [same, unrelated, fresh, cut] : [favorite, unrelated, fresh];
  };
  const query = async q => {
    assert.equal(q, 'R&B house remix');
    return [fresh, track(7, 'Glow (House Remix)', 'Aster'), track(8, 'Cold (Hardstyle Remix)', 'Iris')];
  };
  const rows = await djCandidates(base, empty, radio, async () => [favorite, same, unrelated], query);
  assert.deepEqual(calls, [seed.id, fresh.id]);
  assert.equal(rows[0].id, seed.id);
  assert.equal(rows[0].djSingleSong, true);
  assert.equal(rows[0].djAnchors[0].id, seed.id);
  assert.equal(rows[0].djConsidered, 8);
  assert.equal(rows[1].id, fresh.id);
  assert.deepEqual(rows.map(t => t.id).sort(), [1, 2, 4, 7].map(i => track(i).id));
  assert.ok(rows.find(t => t.id === favorite.id).djLiked);
  assert.ok(rows.every(t => t.djReason && t.djFit > 0 && t.djFit <= 1));
});

test('a playlist supplies its own probes and excludes unrelated likes, shelf fillers and the radio tail', async () => {
  const tracks = Array.from({ length: 20 }, (_, i) => track(100 + i, 'Track ' + i, 'Name ' + i));
  const probes = [];
  const supported = track(44, 'Shared', 'Another artist');
  const radio = async ({ videoId }) => {
    probes.push(videoId);
    return [supported, ...Array.from({ length: 24 }, (_, i) =>
      track(Number(videoId) * 100 + i, 'Option ' + videoId + i, 'Creator ' + i))];
  };
  const rows = await djCandidates({ tracks, discover: true, includeLikes: true }, empty, radio,
    async () => [unrelated, supported], empty);
  assert.equal(probes.length, 5);
  assert.ok(probes.every(id => tracks.some(t => t.id === id)));
  assert.ok(probes.includes(tracks[16].id));
  assert.equal(rows[0].djSource, 'playlist');
  assert.equal(rows[0].djAnchors.length, 5);
  assert.ok(rows.some(t => t.id === supported.id && t.djLiked));
  assert.ok(!rows.some(t => t.id === unrelated.id || t.id === track(10023).id));
});

test('refills keep the original sound when the current track is a manual detour', async () => {
  const result = await djCandidates({ seed: unrelated, anchors: [seed], singleSong: true, discover: true,
    withContinuation: true }, empty, async ({ videoId }) => videoId === seed.id ? [fresh] : [cut, same],
  async () => ({ tracks: [favorite], continuation: 'page2' }), empty);
  assert.deepEqual(result.tracks.map(t => t.id), [fresh.id, favorite.id]);
  assert.equal(result.continuation, 'page2');
  assert.ok(!JSON.stringify(result.tracks).includes('page2'));
});

test('no discovery requests with suggestions off, optional filters preserve the starting track', async () => {
  let calls = 0;
  const unused = async () => { calls++; return []; };
  const rows = await djCandidates({ ...base, discover: false, genres: ['House'] }, empty, unused,
    async () => [favorite, cut, unrelated], unused);
  assert.equal(calls, 0);
  assert.deepEqual(rows.map(t => t.id), [seed.id, favorite.id]);
  assert.deepEqual(rows[0].djGenres, ['House']);
});

test('a nightcore rap seed prefers nightcore rap to regular rap or a slower edit', async () => {
  const rap = track(15, 'Flight (Nightcore Rap)', 'A');
  const related = track(16, 'Rain (Nightcore Rap)', 'B');
  const rows = await djCandidates({ ...base, tracks: [rap] }, empty, async () => [
    track(20, 'Another', 'A', 'Rap'), track(21, 'Rain (Slowed)', 'B'), related,
    track(22, 'Horizon (Nightcore Pop)', 'C')], empty, empty);
  assert.equal(rows[0].id, rap.id);
  assert.equal(rows[1].id, related.id);
  assert.ok(!rows.some(t => t.id === track(20).id || t.id === track(21).id));
});

test('a pop hardstyle seed can find new artists even if radio is unavailable', async () => {
  const edit = track(31, 'Time (Hardstyle Remix)', 'Dua Lipa');
  const next = track(32, 'Emerald (Hardstyle Remix)', 'Britney Spears');
  const rows = await djCandidates({ ...base, tracks: [edit] }, empty,
    async () => { throw Error('unavailable'); }, async () => [unrelated], async () => [next, same]);
  assert.deepEqual(rows.map(t => t.id), [edit.id, next.id]);
});

test('without an explicit source, use likes with shared recommendations', async () => {
  const likes = [seed, favorite, unrelated];
  const rows = await djCandidates({ discover: true }, empty,
    async ({ videoId }) => videoId === seed.id ? [favorite, fresh] : [same],
    async () => likes, empty);
  assert.equal(rows[0].id, seed.id);
  assert.ok(rows.some(row => row.id === favorite.id));
  assert.ok(!rows.some(row => row.id === unrelated.id));
});

test('live refills replace seen tracks with fresh ones when the related lists overlap', async () => {
  const anchor = track(51, 'Glass', 'Aster');
  const current = track(52, 'River', 'Bay');
  const shared = [53, 54, 55].map(id => track(id, 'Shared ' + id, 'Artist ' + id));
  const extension = track(56, 'Window', 'Another artist');
  const next = await djCandidates({ discover: true, seed: current, anchors: [anchor],
    limit: 2, excludeIds: shared.map(t => t.id) }, empty,
    async ({ videoId }) => videoId === anchor.id ? shared : [...shared, extension], empty, empty);
  assert.deepEqual(next.map(t => t.id), [extension.id]);
  const detached = await djCandidates({ discover: true, seed: unrelated, anchors: [anchor],
    limit: 2, excludeIds: shared.map(t => t.id) }, empty,
    async ({ videoId }) => videoId === anchor.id ? shared : [extension], empty, empty);
  assert.deepEqual(detached, []);
});

test('a wider shortlist reuses the same provider results and keeps genre, seed and source variety', async () => {
  const edits = Array.from({ length: 88 }, (_, i) =>
    track(100 + i, 'Track ' + i + ' (House Remix)', 'Artist ' + i, 'House'));
  const load = async candidateLimit => {
    const calls = [];
    const result = await djCandidates({ ...base, genres: ['House'], limit: 40, candidateLimit,
      withContinuation: true },
    async genre => { calls.push(genre); return []; },
    async ({ videoId }) => { calls.push(videoId); return [...edits, unrelated]; },
    async (_, limit) => { calls.push(limit); return { tracks: edits.slice(0, 4), continuation: 'next' }; },
    async query => { calls.push(query); return []; });
    assert.equal(result.continuation, 'next');
    assert.equal(result.tracks[0].id, seed.id);
    assert.equal(result.tracks[0].djConsidered, 90);
    assert.equal(result.tracks[1].djSource, 'liked');
    assert.equal(result.tracks[2].djSource, 'suggestion');
    assert.equal(new Set(result.tracks.map(t => t.id)).size, result.tracks.length);
    assert.ok(!result.tracks.some(t => t.id === unrelated.id));
    return { calls, size: result.tracks.length };
  };
  const normal = await load();
  assert.equal(normal.size, 40);
  assert.ok(normal.calls.includes(40));
  assert.deepEqual(await load(72), { ...normal, size: 72 });
  assert.deepEqual(await load(500), { ...normal, size: 72 });
  assert.deepEqual(await load(4), normal);
});

test('Liked Songs compares all three radios and ignores duplicate evidence and unrelated padding', async () => {
  const [a, b, c] = [11, 12, 13].map(id => track(id, 'Song ' + id, 'Artist ' + id));
  const matches = [31, 32, 33, 34].map(id => track(id, 'Related ' + id, 'Artist ' + id));
  const probes = [];
  const rows = await djCandidates({ discover: true, limit: 40, candidateLimit: 72 }, empty,
    async ({ videoId }) => {
      probes.push(videoId);
      if (videoId === a.id) return Array(8).fill(b);
      return videoId === b.id ? [a, ...matches] : [unrelated];
    }, async () => [a, b, c], empty);
  assert.equal(probes.length, 3);
  assert.equal(rows[0].id, b.id);
  assert.deepEqual(rows.map(t => t.id).sort(), [a, b, ...matches].map(t => t.id).sort());
});

test('rounds rotate distinct source radios and respect opted-out Likes', async () => {
  const anchors = Array.from({ length: 5 }, (_, i) => track(100 + i, 'Song ' + i, 'Artist ' + i));
  const rounds = [];
  const unexpected = async () => { rounds.push('unexpected'); return []; };
  for (let djRound = 0; djRound < 3; djRound++) {
    const ids = [];
    const result = await djCandidates({ seed: anchors[0], anchors, discover: true, includeLikes: false, djRound },
      empty, async ({ videoId }) => { ids.push(videoId); return []; }, unexpected, unexpected);
    assert.deepEqual(result, []);
    assert.equal(ids.filter(id => id === anchors[0].id).length, 1);
    assert.ok(ids.length <= 3);
    rounds.push(ids.slice(0, 2));
  }
  assert.deepEqual(rounds.map(r => r.length), [2, 2, 2]);
  assert.equal(new Set(rounds.slice(0, 2).flat()).size, 4);
  assert.deepEqual(new Set(rounds.flat()), new Set(anchors.map(t => t.id)));
});

test('every live refill probes the latest tail while retaining the source sound and radio budget', async () => {
  const anchors = Array.from({ length: 5 }, (_, i) => track(200 + i, 'Song ' + i + ' (House Remix)', 'Artist ' + i));
  let tail = fresh;
  const seen = new Set([...anchors.map(t => t.id), tail.id]);
  for (const djRound of [1, 2, 3, 4, 5]) {
    const djBreadth = djRound - 1;
    const match = track(250 + djRound, 'Bridge ' + djRound + ' (House Remix)', 'New ' + djRound);
    const calls = [];
    const rows = await djCandidates({ seed: tail, anchors, djRound, djBreadth, discover: true,
      includeLikes: false, excludeIds: [...seen] }, empty, async ({ videoId }) => {
      calls.push(videoId);
      if (videoId === tail.id) return [tail, fresh, match, match, unrelated, cut];
      return [fresh, favorite];
    }, empty, empty);
    assert.equal(calls.filter(id => id === tail.id).length, 1);
    assert.ok(calls.some(id => anchors.some(t => t.id === id)));
    assert.equal(new Set(calls).size, calls.length);
    assert.ok(calls.length <= Math.min(5, 3 + djBreadth));
    assert.deepEqual(rows.map(t => t.id), djRound === 1 ? [favorite.id, match.id] : [match.id]);
    for (const t of rows) seen.add(t.id);
    tail = match;
  }
});

test('a matching favorite can lead to a new edit after previous picks fail, without relaxing filters', async () => {
  const match = track(500, 'Window (House Remix)', 'Usher', 'House');
  const wrongGenre = track(501, 'Dawn (House Remix)', 'Bay', 'Techno');
  const calls = [];
  const result = await djCandidates({ seed, anchors: [seed], singleSong: true, djRound: 0, includeLikes: true,
    discover: true, genres: ['House'], excludeIds: [fresh.id, favorite.id], withContinuation: true },
  empty, async ({ videoId }) => {
    calls.push(videoId);
    return videoId === seed.id ? [fresh, unrelated] : [match, wrongGenre, cut, unrelated, favorite];
  }, async () => ({ tracks: [cut, favorite, unrelated], continuation: 'more' }), empty);
  assert.deepEqual(calls, [seed.id, favorite.id]);
  assert.deepEqual(result.tracks.map(t => t.id), [match.id]);
  assert.equal(result.continuation, 'more');
  assert.equal(result.tracks[0].djSource, 'suggestion');
  assert.ok(!JSON.stringify(result.tracks).includes('more'));
});

test('single song refills explore new radios with no unrelated padding or repeat Likes pages', async () => {
  const neighbors = [601, 602, 603].map(i => track(i, 'Edit ' + i + ' (House Remix)', 'Artist ' + i));
  const references = [];
  const likes = [];
  for (const djRound of [0, 1, 2]) {
    const calls = [];
    const result = await djCandidates({ seed, anchors: [seed], singleSong: true, djRound, discover: true,
      withContinuation: true, includeLikes: true, continuation: djRound === 1 ? 'page2' : '',
      excludeIds: neighbors.map(t => t.id) },
    empty, async ({ videoId }) => {
      calls.push(videoId);
      return videoId === seed.id ? [cut, ...neighbors] : [unrelated, cut];
    }, async (_session, _limit, cursor) => {
      likes.push(cursor);
      return { tracks: [], continuation: 'page2' };
    }, empty);
    assert.deepEqual(result.tracks, []);
    assert.equal(result.continuation, djRound ? '' : 'page2');
    assert.equal(calls.length, 2);
    assert.equal(calls[0], seed.id);
    references.push(calls[1]);
  }
  assert.deepEqual(references, [neighbors[1].id, neighbors[2].id, neighbors[0].id]);
  assert.deepEqual(likes, ['', 'page2']);
});

test('discovery opt-out permits only matching likes and stops at the end of their cursor', async () => {
  let requests = 0;
  const read = async () => { requests++; return { tracks: [unrelated, favorite, cut], continuation: '' }; };
  const input = { seed, anchors: [seed], singleSong: true, discover: false,
    includeLikes: true, withContinuation: true, djRound: 1 };
  const result = await djCandidates({ ...input, continuation: 'last' }, read, read, read, read);
  assert.deepEqual(result.tracks.map(t => t.id), [favorite.id]);
  assert.equal(result.tracks[0].djSource, 'liked');
  assert.deepEqual(await djCandidates({ ...input, djRound: 2 }, read, read, read, read),
    { tracks: [], continuation: '' });
  assert.equal(requests, 1);
});

test('misses widen a live song search with distinct related probes, restricted edit queries and no repeats', async () => {
  const neighbors = Array.from({ length: 32 }, (_, i) => track(800 + i, 'Cut ' + i + ' (House Edit)', 'DJ ' + i));
  const prior = new Set(neighbors.map(t => t.id));
  const probed = new Set();
  const sizes = [];
  for (let round = 0; round <= 4; ++round) {
    const calls = [], queries = [];
    const results = await djCandidates({ seed, anchors: [seed], discover: true, singleSong: true,
      djRound: round, djBreadth: round, includeLikes: false, limit: 40, excludeIds: [...prior] },
    empty, async ({ videoId }) => {
      calls.push(videoId);
      if (videoId === seed.id) return [...neighbors, cut, unrelated];
      const id = Number(videoId);
      const found = track(id + 900, 'New ' + id + ' (House Remix)', 'New artist ' + id);
      return [found, found, cut, unrelated, { ...neighbors[0], id: track(3000 + id).id }];
    }, empty, async (query, _, filters) => {
      queries.push({ query, filters });
      return [track(2000 + round, 'Remix ' + round + ' (House Remix)', 'Remixer ' + round), cut];
    });
    assert.equal(calls.length, Math.min(5, round + 2));
    assert.equal(calls[0], seed.id);
    for (const id of calls.slice(1)) {
      assert.ok(!probed.has(id) && prior.has(id));
      probed.add(id);
    }
    assert.equal(queries.length, round >= 2 ? 1 : 0);
    if (queries.length) {
      assert.match(queries[0].query, /^R&B house remix /);
      assert.deepEqual(queries[0].filters, [round % 2 ? 'videos' : 'songs']);
    }
    for (const song of results) {
      assert.ok(!prior.has(song.id) && song.title.includes('House Remix'));
      prior.add(song.id);
    }
    sizes.push(results.length);
  }
  assert.deepEqual(sizes, [1, 2, 4, 5, 5]);
});

test('larger Likes samples keep the requested style, honor discovery opt-out and stop at 100', async () => {
  const edits = Array.from({ length: 130 }, (_, i) =>
    track(4000 + i, 'Cut ' + i + ' (House Edit)', 'DJ ' + i, 'House'));
  const calls = [];
  const blocked = async () => { calls.push('unexpected'); return []; };
  for (const [djBreadth, candidateLimit] of [40, 55, 70, 85, 140].entries()) {
    const rows = await djCandidates({ seed, anchors: [seed], discover: false, includeLikes: true,
      djRound: djBreadth, djBreadth, continuation: 'next', limit: 40, candidateLimit, genres: ['House'] },
    empty, blocked, async (_, size, cursor) => {
      calls.push([size, cursor]);
      return [unrelated, cut, ...edits, ...edits];
    }, blocked);
    assert.equal(rows.length, Math.min(candidateLimit, 100));
    assert.equal(new Set(rows.map(row => row.id)).size, rows.length);
    assert.ok(rows.every(t => t.djLiked && !t.suggestion && t.mixGenre === 'House'));
  }
  assert.deepEqual(calls, [40, 55, 70, 85, 100].map(n => [n, 'next']));
});

test('sparse recommendations need independent, source-linked radio evidence as the search grows', async () => {
  const source = track(700, 'Glass', 'A');
  const original = [701, 702, 703].map(id => track(id, 'Song ' + id, 'Band ' + id));
  const next = track(704, 'River', 'Another band');
  const input = { seed: source, anchors: [source], djBreadth: 4, djRound: 1, discover: true,
    includeLikes: false, excludeIds: original.map(t => t.id) };
  const load = linked => djCandidates(input, empty, async ({ videoId }) => {
    if (videoId === source.id) return original;
    const same = original.find(t => t.id === videoId);
    return linked ? [same, next, next] : [next, next];
  }, empty, empty);
  assert.deepEqual((await load(true)).map(t => t.id), [next.id]);
  assert.deepEqual(await load(false), []);
});

test('a phonk set keeps its sound through refills and requires independent radio support for untagged edits', async () => {
  const tracks = ['Montagem Um', 'MTG Dois (Slowed)', 'No Batidão', 'Montagem Três', 'UltraFunk', 'A (Slowed)',
    'B (Slowed)', 'C (Slowed)', 'D (Slowed)', 'E (Slowed)', 'F (Slowed)', 'G (Slowed)', 'H', 'I']
    .map((title, i) => track(900 + i, title, 'Source ' + i));
  const sparse = track(1000, 'Miragem', 'Later');
  const speed = track(1001, 'Luzes (Slowed)', 'New');
  const plain = track(1002, 'Unknown (Slowed)', 'Other');
  const tagged = track(1003, 'Pulse (Phonk)', 'Pulse');
  const acoustic = track(1005, 'Tone (Acoustic) (Slowed)', 'Guitar');
  const query = [];
  const search = async q => { query.push(q); return [tagged, plain, unrelated]; };
  const radio = async ({ videoId }) => [sparse, speed, cut, acoustic, unrelated, ...(videoId === tracks[0].id ? [plain, plain] : [])];
  const initial = await djCandidates({ tracks, discover: true, includeLikes: true }, empty,
    radio, async () => [plain], search);
  assert.deepEqual(query, ['brazilian phonk']);
  assert.ok(initial.some(t => t.id === sparse.id && t.djSource === 'suggestion'));
  assert.ok(initial.some(t => t.id === speed.id));
  assert.ok(initial.some(t => t.id === tagged.id));
  assert.ok(!initial.some(t => [plain.id, cut.id, acoustic.id, unrelated.id].includes(t.id)));
  const anchors = initial[0].djAnchors;
  const input = { anchors, seed: tagged, djRound: 2, djBreadth: 3, includeLikes: false,
    discover: true, excludeIds: initial.map(t => t.id) };
  const next = track(1004, 'Rio', 'Latest');
  const loaded = await djCandidates(input, empty, async () => [next, cut, unrelated], empty, search);
  assert.deepEqual(loaded.map(t => t.id), [next.id]);
  assert.equal(query[1], 'brazilian phonk ultrafunk');
  const filtered = await djCandidates({ ...input, genres: ['House'] }, empty, async () => [next], empty, search);
  assert.deepEqual(filtered, []);
  let requests = 0;
  const blocked = async () => { requests++; return []; };
  const privateSet = await djCandidates({ tracks, discover: false }, empty, blocked, empty, blocked);
  assert.ok(privateSet.length && privateSet.every(t => t.djSource === 'playlist'));
  assert.equal(requests, 0);
});
