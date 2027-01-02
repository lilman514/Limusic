// SPDX-License-Identifier: AGPL-3.0-or-later
import test from 'node:test';
import assert from 'node:assert/strict';
import { soundMatch, soundProfile } from '../src/runtime/djSound.js';

test('an R&B house edit favors another R&B house edit over the same artist', () => {
  const seed = soundProfile([{ artist: 'The Weeknd', title: 'Signal (House Remix)' }]);
  assert.equal(seed.query, 'R&B house remix');
  const match = soundMatch(seed, { artist: 'Artist B', title: 'House Flip', tags: ['R&B'] });
  const generic = soundMatch(seed, { title: 'New Record (House Remix)' });
  const singer = soundMatch(seed, { artist: 'The Weeknd', title: 'Another Record' });
  assert.ok(match.score >= 0.7 && match.score > generic.score);
  assert.match(match.reason, /R&B.*house/);
  assert.ok(generic.score > singer.score && singer.score < 0.4);
  assert.ok(soundMatch(seed, { title: 'New Record (Original Mix)' }).conflict);
  assert.ok(soundMatch(seed, { title: 'New Record (Techno Edit)', genre: 'R&B' }).conflict);
});

test('nightcore rap distinguishes the underlying genre, speed and version', () => {
  const seed = soundProfile([{ title: 'Northbound [Nightcore]', genre: 'Hip-Hop/Rap' }]);
  assert.equal(seed.query, 'rap nightcore');
  const rap = soundMatch(seed, { title: 'Nightcore | Rain', genres: ['Hip Hop'] });
  const faster = soundMatch(seed, { title: 'Rain (Sped-Up)', genre: 'rap' });
  const pop = soundMatch(seed, { title: 'Pop Nightcore' });
  assert.ok(rap.score > faster.score && faster.score > pop.score);
  assert.ok(rap.score > soundMatch(seed, { genre: 'rap' }).score);
  assert.ok(soundMatch(seed, { title: 'Rain (Slowed + Reverb)' }).conflict);
  assert.equal(soundProfile([{ title: 'Pop Smoke - Signal (Nightcore)' }]).source, 'rap');
});

test('recognizes energetic pop reworks from tags, title or album', () => {
  const profile = soundProfile([{ tags: ['pop'], album: 'Hardstyle Remixes', title: 'River' }]);
  assert.equal(profile.query, 'pop hardstyle remix');
  const good = soundMatch(profile, { title: 'All Night (Hard Style Bootleg)', genre: 'pop' });
  const plain = soundMatch(profile, { title: 'All Night', genre: 'pop' });
  assert.ok(good.score > 0.8 && plain.score < 0.3);
  assert.ok(soundMatch(profile, { title: 'All Night (Acoustic)' }).conflict);
  assert.equal(soundProfile([{ title: 'Hardstyle Flip', artists: [{ name: 'Katy Perry' }] }]).source, 'pop');
});

test('ordinary titles, artist names and single outliers cannot establish a style', () => {
  for (const title of ['House', 'Our House', 'House of Cards Remix', 'My House (Remix)', 'House of the Sun']) {
    const seed = soundProfile([{ title, artist: 'House Band' }]);
    assert.equal(seed.query, '', title);
    assert.equal(seed.specific, false, title);
  }
  assert.equal(soundProfile([{ title: 'Peak (Hardstyle)' }, { title: 'Rivers' }]).query, '');
  assert.equal(soundProfile([{ title: 'Echoes [House]' }]).query, 'house');
  const profile = soundProfile([{ title: 'Song', artist: 'Band' }]);
  assert.deepEqual(soundMatch(profile, { title: 'More', artist: 'Band' }),
    { score: 0, conflict: false, reason: '' });
});

test('playlist consensus is based on distinct tracks and coherent combinations', () => {
  const a = { id: '1', genre: 'Metal', title: 'A (Nightcore)' };
  const b = { id: '2', genre: 'R&B', title: 'B (Deep House Edit)' };
  const c = { id: '3', genre: 'R&B', title: 'C (Deep House Flip)' };
  const profile = soundProfile([a, a, a, b, c]);
  assert.equal(profile.query, 'R&B deep house remix');
  assert.deepEqual(profile, soundProfile([c, b, a]));
  assert.ok(soundMatch(profile, { genre: 'Deep House' }).score >
    soundMatch(profile, { genre: 'Tech House' }).score);
  assert.equal(soundProfile([a, b]).specific, false);
});

test('explicit labels win over weak artist cues and preserve treatment metadata', () => {
  const seed = soundProfile([{ artist: 'Roddy Ricch', tags: ['rock'], title: 'Different (D&B Edit)' }]);
  assert.equal(seed.query, 'rock drum and bass remix');
  assert.equal(seed.hinted, false);
  const track = { genres: ['rock', 'drum & bass'] };
  assert.ok(soundMatch(seed, track).score > 0.8);
  assert.equal(soundProfile([{ artist: 'Roddy Ricch', title: 'Untitled' }]).query, '');
});

test('recorded tempo helps choose among stylistic matches without implying a match by itself', () => {
  const seed = soundProfile([{ title: 'Side A (Tech House Remix)', tempo: 126 }]);
  const exact = soundMatch(seed, { genre: 'Tech House', title: 'Side B 126 BPM' });
  const half = soundMatch(seed, { genre: 'Tech House', bpm: '63' });
  const far = soundMatch(seed, { genre: 'Tech House', djBpm: 97 });
  assert.equal(exact.score, half.score);
  assert.ok(exact.score > far.score);
  assert.ok(soundMatch(seed, { bpm: 125 }).score < 0.2);
  assert.equal(soundProfile([{ bpm: 'n/a' }, { tempo: 999 }]).bpm, 0);
});

test('profiles are bounded summaries and never turn arbitrary text into a query', () => {
  const profile = soundProfile([{ title: 'private title (House Edit)', artist: 'private artist',
    tags: ['private genre', 'R&B'], id: 'private ID', bpm: 128 }]);
  assert.ok(!JSON.stringify(profile).includes('private'));
  const result = soundMatch(JSON.parse(JSON.stringify(profile)), { tags: ['house', 'R&B'], bpm: 128 });
  assert.ok(result.score > 0.9 && result.score <= 1);
  assert.deepEqual(soundMatch(soundProfile([]), {}), { score: 0, conflict: false, reason: '' });
});

test('recurring Brazilian edit markers outweigh speed labels without classifying generic funk or lone outliers', () => {
  const rows = ['Montagem Azul', 'MTG Brilho (Slowed)', 'O Batidão', 'Fast (Slowed)', 'B (Slowed)',
    'C (Slowed)', 'Funk', 'Night', 'Drive', 'Pulse'].map((title, id) => ({ title, id: String(id) }));
  const profile = soundProfile(rows);
  assert.equal(profile.query, 'brazilian phonk');
  assert.equal(soundProfile([{ title: 'Montagem Sol (Slowed)' }]).style, 'slowed');
  assert.equal(soundProfile([{ title: 'Signal (Slowed)', genre: 'Phonk' }]).style, 'phonk');
  assert.equal(soundProfile([{ title: 'Funk Song' }, { title: 'Uptown Funk' }]).query, '');
  assert.equal(soundProfile([rows[0], rows[0], ...rows.slice(3)]).style, 'slowed');
  assert.ok(soundMatch(profile, { title: 'Phonk edit' }).score >= .5);
  assert.ok(soundMatch(profile, { title: 'MTG Norte' }).score >= .5);
  assert.ok(soundMatch(profile, { title: 'Acoustic' }).conflict);
  assert.ok(soundMatch(profile, { title: 'Ordinary (Slowed)' }).score < .5);
});
