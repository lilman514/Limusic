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

import test from 'node:test';
import assert from 'node:assert/strict';
import { artistTopSongs } from '../src/runtime/artistTopSongs.js';

const column = (...runs) => ({ musicResponsiveListItemFlexColumnRenderer: { text: { runs } } });
function row(id, plays, artist = 'UCexample') {
  return { musicResponsiveListItemRenderer: {
    playlistItemData: { videoId: id },
    flexColumns: [
      column({ text: id }),
      column({ text: 'Example', navigationEndpoint: { browseEndpoint: { browseId: artist,
        browseEndpointContextSupportedConfigs: { browseEndpointContextMusicConfig: { pageType: 'MUSIC_PAGE_TYPE_ARTIST' } }
      } } }),
      column({ text: plays })
    ]
  } };
}
const page = shelf => ({ contents: { singleColumnBrowseResultsRenderer: { tabs: [{ tabRenderer: {
  content: { sectionListRenderer: { contents: [{ musicShelfRenderer: shelf }] } }
} }] } } });
const shelf = { title: { runs: [{ text: 'Top songs' }] }, contents: [row('preview', '')],
  bottomEndpoint: { browseEndpoint: { browseId: 'VLOLAKexample', params: 'songs' } } };

test('artist songs follow continuations and sort by reported plays with stable ties', async () => {
  const requests = [];
  const songs = await artistTopSongs({ browseId: 'UCexample', data: page(shelf), browse: async request => {
    requests.push(request);
    if (!request.continuation)
      return page({ contents: [row('preview', '1.5M plays'), row('tie', '1.5M plays'), row('small', '39K plays')],
        continuations: [{ nextContinuationData: { continuation: 'more' } }] });
    return { continuationContents: { musicShelfContinuation: {
      contents: [row('largest', '1B plays'), row('preview', '1.5M plays'), row('other', '8B plays', 'UCother'),
        row('missing', ''), row('tiny', '1,430 plays')], continuation: 'more'
    } } };
  } });
  assert.deepEqual(requests, [shelf.bottomEndpoint.browseEndpoint, { continuation: 'more' }]);
  assert.deepEqual(songs.map(song => song.id), ['largest', 'preview', 'tie', 'small', 'tiny', 'missing']);
  assert.deepEqual(songs.map(song => song.playCount), [1e9, 15e5, 15e5, 39000, 1430, null]);
  assert.equal(songs.at(-1).index, '6');
});

test('a failed artist expansion still plays the preview and never requests radio', async () => {
  const result = await artistTopSongs({ browseId: 'UCexample', data: page(shelf),
    browse: async () => { throw Error('offline'); } });
  assert.deepEqual(result.map(item => item.id), ['preview']);
});
