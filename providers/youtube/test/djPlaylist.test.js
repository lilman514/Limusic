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

import assert from 'node:assert/strict';
import test from 'node:test';
import { djCandidates } from '../src/runtime/djPlaylist.js';
import { createRuntimeLibrary } from '../src/runtime/library.js';

const song = (index, artist = 'Club') => ({
  id: String(index).padStart(11, '0'), artist, title: 'Song ' + index, durationSeconds: 205,
  isAudioOnly: true, type: 'track', musicVideoType: 'MUSIC_VIDEO_TYPE_ATV'
});
const session = { cookie: 'SAPISID=test-cookie' };
const tracks = [song(1), song(1), song(2), { ...song(3), genre: 'Rock' }, song(4, 'Other')];
const refs = async () => [song(1), song(5)];

test('catalog preview reads public genre shelves as a guest and never writes', async t => {
  await import('../src/runtime/index.js');
  const tile = { musicTwoRowItemRenderer: {
    title: { runs: [{ text: 'House hits' }] }, subtitle: { runs: [{ text: 'Playlist' }] },
    navigationEndpoint: { browseEndpoint: { browseId: 'VLPLhouse', browseEndpointContextSupportedConfigs: {
      browseEndpointContextMusicConfig: { pageType: 'MUSIC_PAGE_TYPE_PLAYLIST' }
    } } }
  } };
  const search = { tabbedSearchResultsRenderer: { tabs: [{ tabRenderer: { content: {
    sectionListRenderer: { contents: [{ musicShelfRenderer: { contents: [tile] } }] }
  } } }] } };
  const row = { musicResponsiveListItemRenderer: {
    playlistItemData: { videoId: song(1).id },
    flexColumns: [{ musicResponsiveListItemFlexColumnRenderer: { text: { runs: [{ text: 'Song 1' }] } } }],
    fixedColumns: [{ musicResponsiveListItemFixedColumnRenderer: { text: { runs: [{ text: '3:25' }] } } }]
  } };
  const browse = { twoColumnBrowseResultsRenderer: { secondaryContents: {
    sectionListRenderer: { contents: [{ musicPlaylistShelfRenderer: { contents: [row] } }] }
  } } };
  const calls = [];
  t.mock.method(globalThis, 'fetch', async (url, init) => {
    const endpoint = /\/youtubei\/v1\/([^?]+)/.exec(url)[1];
    calls.push([endpoint, init.headers.Cookie, JSON.parse(init.body).browseId]);
    return new Response(JSON.stringify({ contents: endpoint === 'search' ? search : browse,
      responseContext: { mainAppWebResponseContext: { loggedOut: true } } }));
  });
  const result = await globalThis.OrchardYouTubeProvider.invoke('catalog.djCandidates',
    { tracks, session, genres: ['House'], discover: false });
  assert.deepEqual(calls, [['search', undefined, undefined], ['browse', undefined, 'VLPLhouse']]);
  assert.deepEqual(result.map(t => t.id), [song(1).id]);
});

test('genre lookup keeps unique library matches and never requests radio by default', async () => {
  let calls = 0;
  const result = await djCandidates({ tracks, session, genres: ['House'] }, refs, () => { calls++; });
  assert.deepEqual(result.map(t => t.title), ['Song 1','Song 2']);
  assert.equal(calls, 0);
  assert.ok(result.every(t => !t.suggestion && t.mixGenre === 'House'));
});

test('optional picks are marked, genre checked and deduplicated', async () => {
  const result = await djCandidates({ tracks, session, genres: ['House'], discover: true },
    refs, async () => [song(1), song(7), song(8, 'Unrelated'), { ...song(9), title: 'DJ set' }]);
  assert.deepEqual(result.filter(t => t.suggestion).map(t => t.title), ['Song 7']);
  assert.ok(result.every(t => t.mixGenre === 'House'));
});

test('missing genre evidence does not silently substitute unrelated songs', async () => {
  const result = await djCandidates({ tracks, session, genres: ['Techno'] }, async () => { throw Error(); });
  assert.deepEqual(result, []);
});

test('DJ set submissions cannot call the playlist creation endpoint', async () => {
  let writes = 0;
  const library = createRuntimeLibrary(async () => { writes++; });
  const payload = { session, title: 'Club', tracks: [song(2), song(1)] };
  await assert.rejects(library.createPlaylist(payload), /device only/);
  await assert.rejects(library.createPlaylist({ ...payload, tracks: [] }), /device only/);
  await assert.rejects(library.createPlaylist({ ...payload, track: song(5) }), /device only/);
  assert.equal(writes, 0);
});

test('no playlist or genres required, signed-in Likes can continue once, with no writes', async t => {
  await import('../src/runtime/index.js');
  const row = i => ({ musicResponsiveListItemRenderer: {
    playlistItemData: { videoId: song(i).id, playlistSetVideoId: 'account-entry' },
    flexColumns: [{ musicResponsiveListItemFlexColumnRenderer: { text: { runs: [{ text: 'Song ' + i }] } } }],
    fixedColumns: [{ musicResponsiveListItemFixedColumnRenderer: { text: { runs: [{ text: '3:25' }] } } }]
  } });
  const next = { continuationItemRenderer: { continuationEndpoint: { continuationCommand: { token: 'more' } } } };
  const page = { contents: { twoColumnBrowseResultsRenderer: { secondaryContents: {
    sectionListRenderer: { contents: [{ musicPlaylistShelfRenderer: { contents: [row(1), next] } }] }
  } } } };
  const more = { continuationContents: { musicPlaylistShelfContinuation: { contents: [row(2), row(1), next] } } };
  const calls = [];
  t.mock.method(globalThis, 'fetch', async (url, init) => {
    const body = JSON.parse(init.body);
    calls.push([new URL(url).pathname, body.browseId || body.continuation, Boolean(init.headers.Cookie)]);
    return new Response(JSON.stringify(body.continuation ? more : page));
  });
  const pool = await globalThis.OrchardYouTubeProvider.invoke('catalog.djCandidates',
    { session, includeLikes: true, tracks: [], genres: [], limit: 15, discover: false });
  assert.deepEqual(calls, [['/youtubei/v1/browse', 'VLLM', true], ['/youtubei/v1/browse', 'more', true]]);
  assert.deepEqual(pool.map(t => t.id).sort(), [song(1).id, song(2).id]);
  assert.ok(pool.every(t => t.djLiked && t.djSource === 'liked' && !t.suggestion && !t.setVideoId));
  const refill = await globalThis.OrchardYouTubeProvider.invoke('catalog.djCandidates',
    { session, seed: song(1), withContinuation: true, continuation: 'more', discover: false });
  assert.deepEqual(calls.slice(2), [['/youtubei/v1/browse', 'more', true]]);
  assert.deepEqual(refill.tracks.map(t => t.id), [song(2).id]);
  assert.equal(refill.continuation, '');
  assert.ok(refill.tracks.every(t => !t.continuation));
});

test('genre preferences follow the seed and a Likes cursor stays outside the playback rows', async () => {
  const readLikes = async (_session, _limit, cursor) => {
    assert.equal(cursor, 'first');
    return { tracks: [song(1), song(2), song(3, 'Other')], continuation: 'second' };
  };
  const next = await djCandidates({ session, seed: song(1), withContinuation: true, continuation: 'first',
    genres: ['House'], discover: false }, refs, null, readLikes);
  assert.deepEqual(next.tracks.map(t => t.id), [song(2).id]);
  assert.deepEqual(next.tracks[0].djGenres, ['House']);
  assert.equal(next.continuation, 'second');
  assert.ok(!JSON.stringify(next.tracks).includes('second'));
});

test('combines a supplied playlist, Likes and opt-in Up Next without copying account or stream data', async () => {
  const supplied = [{ ...song(1), session, streamUrl: 'secret', playlistId: 'PL', queueOrigin: {} }];
  const seeds = [];
  const radio = async ({ videoId }) => {
    seeds.push(videoId);
    return [song(1), song(2), { ...song(2), id: song(12).id }, song(4, 'New artist'),
      { ...song(5), unplayable: true }, { ...song(6), title: 'Podcast episode' }];
  };
  const pool = await djCandidates({ tracks: supplied, session, includeLikes: true, discover: true },
    refs, radio, async () => [song(1), song(2)]);
  assert.deepEqual(seeds, [song(1).id]);
  assert.deepEqual(pool.map(t => [t.id, t.djSource, t.djLiked]), [
    [song(1).id, 'playlist', true], [song(4).id, 'suggestion', false], [song(2).id, 'liked', true]
  ]);
  assert.ok(pool.every(t => !t.session && !t.streamUrl && !t.playlistId && !t.queueOrigin));
});

test('live refill follows its seed, does not return it, and respects discovery opt-out', async () => {
  let radioCalls = 0;
  const seed = song(2);
  const radio = async ({ videoId }) => {
    radioCalls++;
    assert.equal(videoId, seed.id);
    return [seed, { ...seed, id: song(9).id }, song(3)];
  };
  const likes = async () => [seed, song(1)];
  const pool = await djCandidates({ session, seed, discover: true }, refs, radio, likes);
  assert.deepEqual(pool.map(t => t.id), [song(3).id, song(1).id]);
  const likesOnly = await djCandidates({ session, seed, discover: false }, refs, radio, likes);
  assert.deepEqual(likesOnly.map(t => t.id), [song(1).id]);
  assert.equal(radioCalls, 1);
});

test('preview size is capped and repeated artists are spaced apart when possible', async () => {
  const likes = async () => Array.from({ length: 300 }, (_, i) => song(i, 'Artist ' + Math.floor(i / 10)));
  const pool = await djCandidates({ session, limit: 200 }, refs, null, likes);
  assert.equal(pool.length, 100);
  assert.equal(new Set(pool.map(t => t.id)).size, 100);
  for (let i = 2; i < pool.length; ++i) assert.equal(new Set(pool.slice(i - 2, i + 1).map(t => t.artist)).size, 3);
  assert.equal((await djCandidates({ session, limit: 15 }, refs, null, likes)).length, 15);
  assert.equal((await djCandidates({ session, limit: 40, candidateLimit: 72 }, refs, null, likes)).length, 72);
  assert.equal((await djCandidates({ session, limit: 40, candidateLimit: 72, seed: song(999) },
    refs, null, likes)).length, 40);
});

test('an unavailable source falls back only to other permitted sources', async () => {
  const unavailable = async () => { throw new Error('offline'); };
  const local = await djCandidates({ session, tracks: [song(1), song(2)], includeLikes: true, discover: true },
    refs, unavailable, unavailable);
  assert.equal(local.length, 2);
  assert.ok(local.every(t => t.djSource === 'playlist' && !t.djLiked));
  await assert.rejects(djCandidates({ session, discover: false }, refs, unavailable, unavailable), /Liked Songs/);
  const radio = await djCandidates({ session, seed: song(1), discover: true }, refs, async () => [song(2)], unavailable);
  assert.equal(radio[0].djSource, 'suggestion');
});
