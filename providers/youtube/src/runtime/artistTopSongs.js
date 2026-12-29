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

import { asText } from '../catalog/musicText.js';
import { normalizers } from './catalogRequest.js';

function plays(row) {
  const columns = row.musicResponsiveListItemRenderer?.flexColumns || [];
  for (const column of columns.slice(1)) {
    const text = asText(column.musicResponsiveListItemFlexColumnRenderer?.text).trim();
    const match = /^([\d.,\s]+)\s*([KMB])?\s+(?:plays?|views?)$/i.exec(text);
    if (!match) continue;
    const unit = match[2]?.toUpperCase();
    const value = match[1].replace(/\s/g, '').replace(/,/g, unit ? '.' : '');
    const count = Number(value) * ({ K: 1e3, M: 1e6, B: 1e9 }[unit] || 1);
    if (Number.isFinite(count)) return Math.round(count);
  }
  return null;
}

// The artist's song shelf links to a ranked playlist, separate from artist radio.
export async function artistTopSongs(collection) {
  const shelves = normalizers.rawSectionList(collection.data).map(item => item.musicShelfRenderer).filter(Boolean);
  const shelf = shelves.find(item => /^(?:top )?songs$/i.test(asText(item.title)))
    || shelves.find(item => item.bottomEndpoint?.browseEndpoint?.browseId?.startsWith('VLOLAK'));
  if (!shelf) return [];
  const endpoint = shelf.bottomEndpoint?.browseEndpoint
    || shelf.title?.runs?.[0]?.navigationEndpoint?.browseEndpoint
    || shelf.moreContentButton?.buttonRenderer?.navigationEndpoint?.browseEndpoint;
  const songs = new Map();
  function add(rows) {
    for (const row of rows) {
      const song = normalizers.normalizeRawBrowseItem(row);
      if (!song?.id || song.unplayable || !['track', 'song', 'video'].includes(song.type)) continue;
      if (song.artistBrowseIds?.length && !song.artistBrowseIds.includes(collection.browseId)) continue;
      const playCount = plays(row);
      const existing = songs.get(song.id);
      if (!existing || (existing.playCount == null && playCount != null))
        songs.set(song.id, { ...song, playCount });
    }
  }

  const seen = new Set();
  let request = endpoint?.browseId ? endpoint : null;
  while (request) {
    try {
      const page = await collection.browse(request);
      add(normalizers.rawBrowseItemsFromData(page));
      const token = normalizers.browseContinuationTokenFromData(page)
        || normalizers.playlistContinuationTokenFromData(page);
      if (!token || seen.has(token)) break;
      seen.add(token);
      request = { continuation: token };
    } catch {
      // Keep the pages already loaded if the service stops returning results.
      break;
    }
  }
  add(shelf.contents || []);
  return [...songs.values()].sort((a, b) => (b.playCount ?? -1) - (a.playCount ?? -1))
    .map((song, i) => ({ ...song, index: String(i + 1) }));
}
