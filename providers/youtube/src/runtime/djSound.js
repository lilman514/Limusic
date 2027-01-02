// SPDX-License-Identifier: AGPL-3.0-or-later

const slowed = /\b(?:slowed|slow ?mo|daycore)\b/;
const speedLabels = new RegExp(slowed, 'g');
const styles = [
  ['nightcore', /\bnight ?core\b/],
  ['phonk', /\bphonk\b/],
  ['sped up', /\bspee?d ?up\b/],
  ['slowed', slowed],
  ['acoustic', /\b(?:acoustic|unplugged|stripped back|piano version)\b/],
  ['hardstyle', /\b(?:hard ?style|raw ?style|hard dance)\b/],
  ['hardcore', /\b(?:frenchcore|gabber|happy hardcore)\b/],
  ['drum and bass', /\b(?:d ?n ?b|d and b|drum (?:and |n )?bass|liquid dnb|neurofunk)\b/],
  ['dubstep', /\b(?:dubstep|riddim dubstep)\b/],
  ['techno', /\b(?:hard |melodic |peak time )?techno\b/],
  ['house', /\b(?:(?:deep|afro|tech|bass|funky|tropical|future|progressive|electro|piano|latin|vocal) ?house|house music)\b/],
  ['garage', /\b(?:ukg|uk garage|speed garage|2 step garage)\b/],
  ['jersey club', /\bjersey club\b/],
  ['breakbeat', /\bbreak ?beat\b/],
  ['amapiano', /\bamapiano\b/],
  ['lo-fi', /\blo ?fi\b/],
  ['trance', /\b(?:psy ?trance|uplifting trance|vocal trance)\b/],
  ['disco', /\bnu ?disco\b/]
];
const sources = [
  ['R&B', /\b(?:r (?:and |n )?b|rnb|rhythm and blues|neo soul)\b/],
  ['rap', /\b(?:rap|hip ?hop|drill|trap rap)\b/],
  ['K-pop', /\bk ?pop\b/],
  ['pop', /\bpop\b(?! smoke\b)/],
  ['reggaeton', /\breggaeton\b/],
  ['dancehall', /\bdancehall\b/],
  ['reggae', /\breggae\b/],
  ['rock', /\b(?:rock|punk|grunge)\b/],
  ['metal', /\b(?:metal|metalcore)\b/],
  ['country', /\bcountry\b/],
  ['jazz', /\bjazz\b/]
];

// A missing genre on an edit can sometimes be inferred from its credited source.
// This hint is weaker than tags and never enough to admit an unrelated song.
const artistHints = [
  ['R&B', /\b(?:weeknd|sza|brent faiyaz|frank ocean|bryson tiller|summer walker|kehlani|chris brown|usher|jhene aiko)\b/],
  ['rap', /\b(?:roddy ricch|lil baby|lil uzi vert|g herbo|kendrick lamar|travis scott|pop smoke|eminem|juice wrld|21 savage|polo g|gunna)\b/],
  ['pop', /\b(?:katy perry|taylor swift|carly rae jepsen|lady gaga|dua lipa|britney spears|ariana grande|kesha|miley cyrus)\b/]
];

function words(value) {
  if (typeof value !== 'string') return '';
  return value.slice(0, 512).normalize('NFKD').replace(/\p{M}/gu, '').toLowerCase()
    .replace(/&/g, ' and ').replace(/[^\p{L}\p{N}]+/gu, ' ').trim();
}

function list(value) {
  return (Array.isArray(value) ? value.slice(0, 12) : [value]).map(v => words(v?.name || v))
    .filter(Boolean).join(' ');
}

function first(entries, text) {
  return entries.find(([, pattern]) => pattern.test(text))?.[0] || '';
}

const edited = /\b(?:remix(?:es)?|rmx|edit|mash ?up|bootleg|flip|rework|club mix|vip mix)\b/;
const version = /\b(?:remix(?:es)?|rmx|edit|mix|mixes|mash ?up|bootleg|flip|rework|version|hits|anthems|classics)\b/;
const styleLabel = /\b(house|disco|trance|trap|garage) (?:club |radio |extended )?(?:remix(?:es)?|rmx|edit|mix|mixes|flip|bootleg|rework|version|hits|anthems|classics)\b/;
const houseVariant = /\b(deep|afro|tech|bass|funky|tropical|future|progressive|electro|piano|latin|vocal) ?house\b/;

function treatment(tags, text, versions, labels) {
  // Ambiguous words need a tag or a version label. "House of Cards" is just a title.
  const explicit = labels.find(v => /^(?:house|disco|trance|trap|garage)$/.test(v));
  return first(styles, text) || styleLabel.exec(versions)?.[1] || explicit || first(styles, tags) ||
    /\b(house|disco|trance|trap|garage)\b/.exec(tags)?.[1] || '';
}

function bpmOf(track, text) {
  const marked = /\b(\d{2,3}) ?bpm\b/.exec(text)?.[1];
  for (const value of [track.djBpm, track.bpm, track.tempo, marked]) {
    const n = Number(value);
    if (n >= 45 && n <= 240) return n;
  }
  return 0;
}

const brazilianEdit = /\b(?:brazilian (?:funk|phonk)|funk (?:brasileiro|mandelao|carioca)|ultrafunk|batidao)\b/;
const montage = /^(?:montagem|mtg) \S/;

function describe(track) {
  const tags = [track.genre, track.genres, track.tags, track.mixGenre].map(list).join(' ');
  const raw = [track.title, track.album?.name || track.album].filter(v => typeof v === 'string');
  const text = raw.map(words).join(' ');
  const parts = raw.map(v => v.slice(0, 512).split(/[()[\]|\u2013\u2014]|\s-\s/).map(words));
  const labels = parts.flatMap(group => group.slice(1));
  const versions = parts.flat().filter(v => version.test(v)).join(' | ');
  const artist = [list(track.artist), list(track.artists)].join(' ');
  let style = treatment(tags, text, versions, labels);
  const underlying = style === 'slowed' ?
    treatment(tags.replace(speedLabels, ''), text.replace(speedLabels, ''), versions, labels) : style;
  if (underlying === 'phonk') style = underlying;
  const remix = edited.test(text) || edited.test(tags);
  const source = first(sources, tags) || first(sources, style ? text : versions);
  const brazilian = underlying === 'phonk' || (!underlying && !source) ?
    brazilianEdit.test(text + ' ' + tags) || raw.some(value => montage.test(words(value))) : false;
  const hint = !source && first(artistHints, artist + ' ' + (style || remix ? words(track.title) : ''));
  const variant = style === 'house' ? houseVariant.exec(text + ' ' + tags)?.[1] : '';
  return { style, variant: variant || '', source: source || hint || '', hinted: Boolean(hint), remix, brazilian,
    sparse: !underlying && !source && !tags.trim(),
    original: /\b(?:original mix|original version|album version)\b/.test(text), bpm: bpmOf(track, text) };
}

// Require agreement across distinct records. No single outlier decides the sound of a playlist.
function dominant(rows, key) {
  const counts = new Map();
  for (const row of rows) {
    const value = row[key];
    if (value) counts.set(value, (counts.get(value) || 0) + 1);
  }
  const [[label, count] = [], [, next = 0] = []] = [...counts].sort((a, b) => b[1] - a[1]);
  if (!count || count <= next || (count === 1 && rows.length > 1)) return '';
  return count / rows.length >= 0.4 || (count >= 2 * next && count / rows.length >= 0.25) ? label : '';
}

function tempoCenter(rows) {
  const bpms = rows.map(row => row.bpm).filter(Boolean).sort((a, b) => a - b);
  if (bpms.length < Math.ceil(rows.length / 2) || !bpms.length) return 0;
  const middle = bpms[Math.floor(bpms.length / 2)];
  return bpms.filter(v => tempoDistance(v, middle) < 0.1).length > bpms.length / 2 ? middle : 0;
}

function tempoDistance(a, b) {
  const ratio = Math.abs(Math.log2(a / b));
  return Math.min(ratio, Math.abs(1 - ratio));
}

export function soundProfile(tracks) {
  const seen = new Set();
  const rows = [];
  for (const track of tracks || []) {
    if (!track || typeof track !== 'object') continue;
    const key = track.id || (track.title && words(track.title) + '/' + list(track.artist));
    if (key && seen.has(key)) continue;
    if (key) seen.add(key);
    rows.push(describe(track));
  }
  // A speed label alone is weak evidence beside recurring genre cues.
  const tagged = rows.filter(row => row.brazilian);
  const family = rows.map(row => ({ style: row.brazilian ? 'phonk' : row.style === 'slowed' ? '' : row.style }));
  const phonk = dominant(family, 'style') === 'phonk' && (tagged.length >= 2 || rows.some(row => row.style === 'phonk'));
  const style = phonk ? 'phonk' : dominant(rows, 'style');
  const anchors = style ? rows.filter(row => row.style === style || (phonk && row.brazilian)) : rows;
  const variant = phonk && tagged.length >= anchors.length / 2 ? 'brazilian' : dominant(anchors, 'variant');
  const source = dominant(anchors, 'source');
  const hinted = Boolean(source) && anchors.every(row => row.source !== source || row.hinted);
  const remix = anchors.length > 0 && anchors.filter(row => row.remix).length >= anchors.length / 2;
  const query = style || (source && remix) ?
    [source, variant, style, remix && 'remix'].filter(Boolean).join(' ') : '';
  return { query, style, variant, source, hinted, remix, specific: Boolean(style), bpm: tempoCenter(anchors) };
}

function sameFamily(style, other) {
  return (style === 'nightcore' && other === 'sped up') || (other === 'nightcore' && style === 'sped up');
}

export function soundMatch(profile, track) {
  const row = describe(track || {});
  const brazilian = profile.style === 'phonk' && profile.variant === 'brazilian' && row.brazilian;
  const sparse = profile.style === 'phonk' && !profile.remix && !brazilian && row.sparse;
  const exact = profile.style && (row.style === profile.style || brazilian);
  const related = sameFamily(profile.style, row.style);
  const conflictingStyle = profile.specific && row.style && !exact && !related && !sparse;
  if (conflictingStyle || (profile.remix && row.original && !row.remix))
    return { score: 0, conflict: true, reason: '' };

  const commonSource = profile.source && row.source === profile.source;
  const inferred = profile.hinted || row.hinted;
  const reasons = [];
  let score = 0;
  if (exact || related) {
    score += exact ? 0.64 : 0.52;
    const variant = brazilian || (row.variant && row.variant === profile.variant);
    if (variant) score += 0.08;
    else if (profile.variant && row.variant) score -= 0.08;
    reasons.push(variant ? profile.variant + ' ' + profile.style : row.style);
    if (commonSource) score += inferred ? 0.15 : 0.23;
    else if (profile.source && row.source) score -= inferred ? 0.06 : 0.2;
  } else if (commonSource) {
    score += profile.specific || inferred ? 0.16 : 0.62;
  }
  if (commonSource) reasons.unshift(row.source);
  if (profile.remix && row.remix) {
    score += exact || related ? 0.04 : profile.specific ? 0.1 : 0.32;
    reasons.push('remix');
  }
  if (profile.bpm && row.bpm) {
    const distance = tempoDistance(profile.bpm, row.bpm);
    if (distance < 0.1) {
      score += 0.12 * (1 - distance / 0.1);
      reasons.push('close tempo');
    } else if (distance > 0.18) score *= 0.73;
  }
  return { score: Math.max(0, Math.min(1, score)), conflict: false, reason: reasons.join(' · '),
    ...(sparse ? { sparse: true } : {}) };
}
